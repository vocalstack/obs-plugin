// A caption and the silence that clears it (src/caption-track.cpp): the
// clear comes as it always did, and a caption written again or taken back
// after it is said apart (rewritten), for a scene source that still shows
// it. Every track waits out the same 8 s, once. Run with tests/run.sh.
#include "../src/caption-track.hpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

// A track and what it said, in order: "show <speaker>|<words>", "clear",
// "silence", "rewritten <speaker>|<words>", "taken back".
struct Heard {
	CaptionTrack track;
	QStringList said;

	explicit Heard(const QString &lang = QString())
	{
		track.setLanguage(lang);
		QObject::connect(&track, &CaptionTrack::caption, &track,
				 [this](const QString &speaker, const QString &text, bool, bool silence) {
					 said << (!text.isEmpty() ? "show " + speaker + "|" + text : silence ? "silence" : "clear");
				 });
		QObject::connect(&track, &CaptionTrack::rewritten, &track,
				 [this](const QString &speaker, const QString &text, bool) {
					 said << (text.isEmpty() ? QStringLiteral("taken back")
								 : "rewritten " + speaker + "|" + text);
				 });
	}
	void is(const char *what, const QStringList &want)
	{
		const bool ok = said == want;
		std::printf("%s %s: %s\n", ok ? "ok  " : "FAIL", what, said.join(QStringLiteral(" / ")).toUtf8().constData());
		if (!ok) {
			std::printf("     want %s\n", want.join(QStringLiteral(" / ")).toUtf8().constData());
			failures++;
		}
	}
};

static QJsonObject committed(qint64 seq, const QString &text, int speaker = -1, const QJsonObject &translations = {})
{
	QJsonObject segment{{"seq", seq}, {"text", text}};
	if (speaker >= 0)
		segment.insert("speaker", speaker);
	if (!translations.isEmpty())
		segment.insert("translations", translations);
	return QJsonObject{{"type", "transcript.committed"}, {"segment", segment}};
}

// The same row, said in `language`.
static QJsonObject said_in(const QString &language, QJsonObject frame)
{
	const QString row = frame.contains("sentence") ? QStringLiteral("sentence") : QStringLiteral("segment");
	QJsonObject o = frame.value(row).toObject();
	o.insert("language", language);
	frame.insert(row, o);
	return frame;
}

static QJsonObject sentence(const QJsonArray &seqs, const QString &text, const QJsonObject &translations = {})
{
	QJsonObject s{{"seqs", seqs}, {"text", text}, {"status", "closed"}};
	if (!translations.isEmpty())
		s.insert("translations", translations);
	return QJsonObject{{"type", "transcript.sentence"}, {"sentence", s}};
}

static QJsonObject amended(qint64 seq, const QString &text)
{
	return QJsonObject{{"type", "transcript.amended"}, {"seq", seq}, {"text", text}};
}

static QJsonObject corrected(qint64 seq, const QString &text, const QString &sentenceText = QString())
{
	return QJsonObject{{"type", "transcript.corrected"}, {"seq", seq}, {"text", text}, {"sentenceText", sentenceText}};
}

static QJsonObject retracted(qint64 seq)
{
	return QJsonObject{{"type", "transcript.retracted"}, {"seqs", QJsonArray{seq}}};
}

static QJsonObject ana()
{
	return QJsonObject{{"type", "transcript.speakerNumbers"},
			   {"speakers", QJsonArray{QJsonObject{{"speaker", 0}, {"number", 1}, {"name", "Ana"}}}}};
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);

	// Before the silence.
	Heard amendLate, amendInTime, correctLate, correctSentence, retractLate, nextCaption, heldLate, labelled;
	Heard translated(QStringLiteral("es")), lateTranslation(QStringLiteral("es"));
	amendLate.track.onFrame(committed(1, "helo"));
	amendInTime.track.onFrame(committed(1, "helo"));
	amendInTime.track.onFrame(amended(1, "hello"));
	correctLate.track.onFrame(committed(1, "teh cat"));
	correctSentence.track.onFrame(committed(1, "one"));
	correctSentence.track.onFrame(committed(2, "two"));
	correctSentence.track.onFrame(QJsonObject{
		{"type", "transcript.sentence"},
		{"sentence", QJsonObject{{"seqs", QJsonArray{1, 2}}, {"text", "one two"}, {"status", "final"}}}});
	retractLate.track.onFrame(committed(1, "nothing said"));
	nextCaption.track.onFrame(committed(1, "old"));
	translated.track.onFrame(committed(1, "hello", -1, QJsonObject{{"es", "hola"}}));
	heldLate.track.onFrame(committed(1, "before"));
	CaptionTrack::setLabelMode(QStringLiteral("on"));
	labelled.track.onFrame(ana());
	labelled.track.onFrame(committed(1, "helo", 0));
	lateTranslation.track.onFrame(ana());
	lateTranslation.track.onFrame(committed(1, "one", 0, QJsonObject{{"es", "uno"}}));
	CaptionTrack::setLabelMode(QStringLiteral("off"));
	amendInTime.is("amended in time: shown again, as before", {"show |helo", "show |hello"});
	correctSentence.is("a sentence takes its rows' place", {"show |one", "show |two", "show |one two"});
	labelled.is("a speaker with a name", {"show Ana|helo"});

	// Captions in the language spoken: VocalStack translates no line into its
	// own language, so each is shown as it was said, at once.
	const QString pl = QStringLiteral("pl");
	Heard own(pl), ownLate(pl), ownRegion(QStringLiteral("pt-BR")), regionOwn(QStringLiteral("pt")), mixed(pl), waits(pl),
		unknown(pl);
	own.track.onFrame(said_in(pl, committed(1, "Czy to działa?")));
	own.is("spoken in the caption language: shown at once", {"show |Czy to działa?"});
	own.track.onFrame(said_in(pl, sentence({1}, "Czy to coś działa?")));
	own.track.onFrame(amended(1, "Czy to coś działa? Halo?"));
	own.track.onFrame(corrected(1, "Halo?"));
	own.is("  its sentence, an amend and a correction too",
	       {"show |Czy to działa?", "show |Czy to coś działa?", "show |Czy to coś działa? Halo?", "show |Halo?"});
	own.track.onFrame(retracted(1));
	check("  and taken back", own.said.value(own.said.size() - 1) == QLatin1String("clear"));
	ownLate.track.onFrame(said_in(pl, committed(1, "Halo")));
	ownRegion.track.onFrame(said_in("pt", committed(1, "Olá")));
	ownRegion.is("a regional variant of the language spoken", {"show |Olá"});
	regionOwn.track.onFrame(said_in("pt_PT", committed(1, "Olá")));
	regionOwn.is("  and the other way round", {"show |Olá"});

	// Another language still waits for its translation, never shown as said.
	waits.track.onFrame(said_in("en", committed(1, "hello")));
	waits.track.onFrame(said_in("en", sentence({1}, "Hello.")));
	waits.track.onFrame(amended(1, "Hello!"));
	waits.is("spoken in another language: waits", {});
	waits.track.onFrame(said_in("en", sentence({1}, "Hello!", QJsonObject{{"pl", "Cześć!"}})));
	waits.track.onFrame(amended(1, "Hello?"));
	waits.is("  until its translation comes", {"show |Cześć!"});
	unknown.track.onFrame(committed(1, "hm"));
	unknown.is("a line whose language is not known waits too", {});

	// Both languages in one stream, each line by its own.
	mixed.track.onFrame(said_in("en", committed(1, "one", -1, QJsonObject{{"pl", "jeden"}})));
	mixed.track.onFrame(said_in(pl, committed(2, "dwa")));
	mixed.track.onFrame(said_in("en", committed(3, "three")));
	mixed.track.onFrame(
		QJsonObject{{"type", "transcript.translated"}, {"seq", 3}, {"translations", QJsonObject{{"pl", "trzy"}}}});
	mixed.track.onFrame(amended(3, "three!"));
	mixed.is("two languages spoken: each line by its own", {"show |jeden", "show |dwa", "show |trzy"});

	// The silence: every track clears, once, with nothing else said.
	Heard *all[] = {&amendLate, &amendInTime, &correctLate, &correctSentence, &retractLate,
			&nextCaption, &translated,  &heldLate,	  &labelled,	    &lateTranslation,
			&ownLate};
	QElapsedTimer waited;
	waited.start();
	auto silent = [&all]() {
		for (Heard *h : all)
			if (h->said.last() != QLatin1String("silence"))
				return false;
		return true;
	};
	while (!silent() && waited.elapsed() < 12000)
		QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 100);
	check("every caption clears after the silence", silent());
	// Qt's timers may be a twentieth early.
	check("  some 8 s after the last words", waited.elapsed() >= 7000);
	amendLate.is("the clear is the silence's, and the only thing said", {"show |helo", "silence"});

	// After it. Written again: told apart, not shown again.
	amendLate.track.onFrame(amended(1, "hello"));
	amendLate.is("amended after the silence", {"show |helo", "silence", "rewritten |hello"});
	amendLate.track.onFrame(amended(1, "hello there"));
	amendLate.is("  and again", {"show |helo", "silence", "rewritten |hello", "rewritten |hello there"});
	amendLate.track.onFrame(amended(7, "another row"));
	check("  a row it was not made from says nothing", amendLate.said.size() == 4);
	amendInTime.track.onFrame(amended(1, "hello!"));
	amendInTime.is("amended before and after", {"show |helo", "show |hello", "silence", "rewritten |hello!"});
	correctLate.track.onFrame(corrected(1, "the cat"));
	correctLate.is("corrected after the silence", {"show |teh cat", "silence", "rewritten |the cat"});
	correctSentence.track.onFrame(corrected(1, "won", "won two"));
	correctSentence.is("a sentence's row corrected: the sentence",
			   {"show |one", "show |two", "show |one two", "silence", "rewritten |won two"});
	CaptionTrack::setLabelMode(QStringLiteral("on"));
	labelled.track.onFrame(amended(1, "hello"));
	CaptionTrack::setLabelMode(QStringLiteral("off"));
	labelled.is("written again, by the same speaker", {"show Ana|helo", "silence", "rewritten Ana|hello"});

	ownLate.track.onFrame(amended(1, "Halo?"));
	ownLate.is("spoken in the caption language, amended after the silence",
		   {"show |Halo", "silence", "rewritten |Halo?"});

	// Taken back: once, and nothing after.
	retractLate.track.onFrame(retracted(1));
	retractLate.is("retracted after the silence", {"show |nothing said", "silence", "taken back"});
	retractLate.track.onFrame(retracted(1));
	retractLate.track.onFrame(amended(1, "something"));
	retractLate.track.onFrame(corrected(1, "something"));
	check("  then nothing more about it", retractLate.said.size() == 3);

	// The next caption: the one before it is over.
	nextCaption.track.onFrame(committed(2, "new"));
	nextCaption.track.onFrame(amended(1, "older"));
	nextCaption.track.onFrame(corrected(1, "older"));
	nextCaption.track.onFrame(retracted(1));
	nextCaption.is("a new caption after the silence", {"show |old", "silence", "show |new"});
	nextCaption.track.onFrame(amended(2, "newer"));
	nextCaption.is("  which is amended as ever", {"show |old", "silence", "show |new", "show |newer"});

	// Held: a clear of its own, as before, and that is the end of it.
	heldLate.track.onFrame(QJsonObject{{"type", "transcript.held"}, {"held", true}});
	heldLate.track.onFrame(amended(1, "after"));
	heldLate.is("held after the silence", {"show |before", "silence", "clear"});

	// A translated caption waits for its own translation, as before: the
	// amend says nothing, the translation shows it again.
	translated.track.onFrame(amended(1, "hello again"));
	translated.is("translated: an amend says nothing", {"show |hola", "silence"});
	translated.track.onFrame(QJsonObject{
		{"type", "transcript.translated"}, {"seq", 1}, {"translations", QJsonObject{{"es", "hola otra vez"}}}});
	translated.is("  its translation shows it", {"show |hola", "silence", "show |hola otra vez"});

	// A row whose translation comes after the silence takes no speaker from
	// the caption it cleared, as before.
	CaptionTrack::setLabelMode(QStringLiteral("on"));
	lateTranslation.track.onFrame(committed(2, "two", 0));
	lateTranslation.track.onFrame(
		QJsonObject{{"type", "transcript.translated"}, {"seq", 2}, {"translations", QJsonObject{{"es", "dos"}}}});
	CaptionTrack::setLabelMode(QStringLiteral("off"));
	lateTranslation.is("a translation after the silence", {"show Ana|uno", "silence", "show |dos"});

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
