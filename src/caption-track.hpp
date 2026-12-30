#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

// What to caption from one subscribe socket, in one language: the newest
// row the moment it is heard, replaced by its sentence when that comes,
// rewritten when the engine amends it or a person corrects it, and cleared
// a while after the last words. One per language the stream's captions and
// the scene's caption sources ask for (CaptionFeeds).
class CaptionTrack : public QObject {
	Q_OBJECT

public:
	explicit CaptionTrack(QObject *parent = nullptr);

	// The language captions are in: empty, as spoken; else a translation
	// target ("es"), whose caption waits for its translation, except of a
	// line said in that language already: shown as spoken.
	void setLanguage(const QString &language) { lang = language; }
	QString language() const { return lang; }
	// A new transcription, or a socket opened afresh: nothing is shown.
	void reset();
	// One frame of the subscribe socket, replays already left out.
	void onFrame(const QJsonObject &frame);
	// Clear what is shown, now.
	void clear();
	// The dock's Speaker labels, for every track: "off" (none), "on" (from
	// the first speaker), "auto" (once a second is heard). Off at first.
	static void setLabelMode(const QString &mode);

signals:
	// The words to caption, and who said them ("Speaker 2", a name) once
	// more than one speaker has been heard; empty words clear it. `named`:
	// the label is a person's name, not the bare "Speaker 2". `silence`:
	// cleared only because nothing was said for a while, so what keeps a
	// caption for a time of its own (a scene source) may leave it.
	void caption(const QString &speaker, const QString &text, bool named, bool silence);
	// After a silence clear: the caption it cleared was written again
	// (amended, corrected) or, with empty words, taken back. For what
	// still shows that caption (a scene source that hides it later, or
	// never); everything else let it go at the clear and takes no notice.
	void rewritten(const QString &speaker, const QString &text, bool named);

private:
	// `said`: the words are those spoken, not a translation.
	void show(const QString &words, const QList<qint64> &seqs, int speaker, bool said);
	void rewrite(const QString &words, int speaker);
	void forget();
	QString speakerLabel(int speaker) const;

	QString lang;
	QTimer hold;
	qint64 lastSeq = -1;
	// The rows the caption on screen was made from, and who spoke them.
	QList<qint64> shownSeqs;
	int shownSpeaker = -1;
	// Whether it is the words said: what is written again (amended,
	// corrected) is then shown at once.
	bool shownSaid = false;
	// The same for the caption the silence cleared, until the next caption
	// or clear: `rewritten` is about it.
	QList<qint64> leftSeqs;
	int leftSpeaker = -1;
	bool leftSaid = false;
	// The transcription sends sentences: the caption is made from them
	// only, not also from the rows they are made of.
	bool sentences = false;
	struct Speaker {
		int number = 0;
		QString name;
	};
	QHash<int, Speaker> speakers;
};
