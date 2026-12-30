#include "caption-track.hpp"

#include <QJsonArray>

// A caption stays this long after the last words.
static const int CAPTION_HOLD_MS = 8000;

CaptionTrack::CaptionTrack(QObject *parent) : QObject(parent)
{
	hold.setSingleShot(true);
	hold.setInterval(CAPTION_HOLD_MS);
	connect(&hold, &QTimer::timeout, this, [this]() {
		// Let go here as it always was; its rows are kept apart, for what
		// shows it longer (rewritten).
		const QList<qint64> seqs = shownSeqs;
		const int speaker = shownSpeaker;
		const bool said = shownSaid;
		forget();
		leftSeqs = seqs;
		leftSpeaker = speaker;
		leftSaid = said;
		emit caption(QString(), QString(), false, true);
	});
}

void CaptionTrack::reset()
{
	hold.stop();
	lastSeq = -1;
	sentences = false;
	speakers.clear();
	clear();
}

void CaptionTrack::forget()
{
	hold.stop();
	shownSeqs.clear();
	shownSpeaker = -1;
	shownSaid = false;
	leftSeqs.clear();
	leftSpeaker = -1;
	leftSaid = false;
}

void CaptionTrack::clear()
{
	forget();
	emit caption(QString(), QString(), false, false);
}

// "pt" of "pt-BR" and "pt_BR": VocalStack translates no line into the
// language it was said in, a regional variant of it included.
static QString family(const QString &code)
{
	return code.section('-', 0, 0).section('_', 0, 0).trimmed().toLower();
}

// Whether a row is captioned with the words said: captions as spoken, or a
// row said in the caption language already, whose translation never comes.
static bool as_said(const QJsonObject &row, const QString &lang)
{
	return lang.isEmpty() || family(row.value("language").toString()) == family(lang);
}

// The words to show from a row: what was said, or its translation in the
// caption language; empty while that has not come.
static QString shown(const QJsonObject &row, const QString &lang)
{
	if (as_said(row, lang))
		return row.value("text").toString();
	return row.value("translations").toObject().value(lang).toString();
}

static QList<qint64> seqs_of(const QJsonValue &v)
{
	QList<qint64> seqs;
	for (const QJsonValue s : v.toArray())
		seqs.append(s.toInteger());
	return seqs;
}

static int speaker_of(const QJsonObject &row)
{
	return row.value("speaker").isDouble() ? row.value("speaker").toInt() : -1;
}

// "Name" or "Speaker 2", from VocalStack's numbering; empty until more
// than one speaker has been heard (one speaker needs no label).
static QString label_mode = QStringLiteral("off");

void CaptionTrack::setLabelMode(const QString &mode)
{
	label_mode = mode.isEmpty() ? QStringLiteral("off") : mode;
}

QString CaptionTrack::speakerLabel(int speaker) const
{
	if (label_mode == QLatin1String("off"))
		return QString();
	const int needed = label_mode == QLatin1String("on") ? 1 : 2;
	if (speaker < 0 || speakers.size() < needed || !speakers.contains(speaker))
		return QString();
	const Speaker &s = speakers.value(speaker);
	return s.name.isEmpty() ? tr("Speaker %1").arg(s.number) : s.name;
}

void CaptionTrack::show(const QString &words, const QList<qint64> &seqs, int speaker, bool said)
{
	if (words.isEmpty())
		return;
	shownSeqs = seqs;
	shownSpeaker = speaker;
	shownSaid = said;
	leftSeqs.clear();
	leftSpeaker = -1;
	leftSaid = false;
	const QString label = speakerLabel(speaker);
	emit caption(label, words, !label.isEmpty() && !speakers.value(speaker).name.isEmpty(), false);
	hold.start();
}

// The caption the silence cleared, in new words: nothing is shown again and
// no time starts, only what still shows it is told.
void CaptionTrack::rewrite(const QString &words, int speaker)
{
	if (words.isEmpty())
		return;
	leftSpeaker = speaker;
	const QString label = speakerLabel(speaker);
	emit rewritten(label, words, !label.isEmpty() && !speakers.value(speaker).name.isEmpty());
}

void CaptionTrack::onFrame(const QJsonObject &f)
{
	const QString type = f.value("type").toString();
	if (type == "transcript.committed") {
		const QJsonObject seg = f.value("segment").toObject();
		lastSeq = seg.value("seq").toInteger(lastSeq);
		// Shown the moment it is heard, as the dashboard does; the sentence
		// it belongs to takes its place when it comes. A translated caption
		// waits for its translation.
		show(shown(seg, lang), {lastSeq}, speaker_of(seg), as_said(seg, lang));
	} else if (type == "transcript.translated" && !lang.isEmpty()) {
		const qint64 seq = f.value("seq").toInteger(-1);
		if (!sentences && seq == lastSeq)
			show(f.value("translations").toObject().value(lang).toString(), {seq}, shownSpeaker, false);
	} else if (type == "transcript.sentence") {
		// Sent again as the sentence grows and when its translation comes.
		sentences = true;
		const QJsonObject sentence = f.value("sentence").toObject();
		if (sentence.value("status").toString() == "dropped")
			return;
		const QList<qint64> seqs = seqs_of(sentence.value("seqs"));
		// The caption follows the sentence that holds the newest row; an
		// older one, finished late, does not pull the caption back.
		if (seqs.contains(lastSeq))
			show(shown(sentence, lang), seqs, speaker_of(sentence), as_said(sentence, lang));
	} else if (type == "transcript.amended") {
		// The row on screen, written again. A translated caption waits for
		// the amend's own translation (transcript.translated, same seq).
		const qint64 seq = f.value("seq").toInteger(-1);
		if (shownSaid && shownSeqs == QList<qint64>{seq})
			show(f.value("text").toString(), {seq},
			     f.value("speaker").isDouble() ? f.value("speaker").toInt() : shownSpeaker, true);
		else if (leftSaid && leftSeqs == QList<qint64>{seq})
			rewrite(f.value("text").toString(),
				f.value("speaker").isDouble() ? f.value("speaker").toInt() : leftSpeaker);
	} else if (type == "transcript.corrected") {
		// Somebody corrected a line in the dashboard.
		const qint64 seq = f.value("seq").toInteger(-1);
		if (shownSaid && shownSeqs.contains(seq)) {
			const QString sentenceText = f.value("sentenceText").toString();
			show(shownSeqs.size() > 1 && !sentenceText.isEmpty() ? sentenceText : f.value("text").toString(),
			     shownSeqs, shownSpeaker, true);
		} else if (leftSaid && leftSeqs.contains(seq)) {
			const QString sentenceText = f.value("sentenceText").toString();
			rewrite(leftSeqs.size() > 1 && !sentenceText.isEmpty() ? sentenceText : f.value("text").toString(),
				leftSpeaker);
		}
	} else if (type == "transcript.retracted") {
		// Rows taken back (another language than the engine read); the
		// engine that reads it sends them again.
		const QList<qint64> seqs = seqs_of(f.value("seqs"));
		if (seqs.contains(lastSeq))
			lastSeq = -1; // its translation, if late, is not shown either
		for (qint64 seq : seqs) {
			if (shownSeqs.contains(seq)) {
				clear();
				break;
			}
			// Cleared by the silence already: taken back where it still shows.
			if (leftSeqs.contains(seq)) {
				leftSeqs.clear();
				leftSpeaker = -1;
				emit rewritten(QString(), QString(), false);
				break;
			}
		}
	} else if (type == "transcript.held") {
		// Rows from here wait until the language is known: no caption
		// meanwhile (the last one would sit over speech it is not).
		if (f.value("held").toBool())
			clear();
	} else if (type == "transcript.speakerNumbers") {
		// Every speaker's number and name, in full.
		speakers.clear();
		for (const QJsonValue v : f.value("speakers").toArray()) {
			const QJsonObject s = v.toObject();
			speakers.insert(s.value("speaker").toInt(), {s.value("number").toInt(), s.value("name").toString()});
		}
	} else if (type == "transcript.speakerNamed") {
		const int speaker = f.value("speaker").toInt();
		if (speakers.contains(speaker))
			speakers[speaker].name = f.value("name").toString();
	}
}
