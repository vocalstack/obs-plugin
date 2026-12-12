// The silence lines (src/silence.cpp). Run with tests/run.sh.
#include "../src/silence.hpp"

#include <QJsonDocument>
#include <cstdio>

static int failures = 0;
static void eq(const char *what, const QString &got, const char *want)
{
	const bool ok = got == QString::fromUtf8(want);
	std::printf("%s %s: \"%s\"%s%s\n", ok ? "ok  " : "FAIL", what, got.toUtf8().constData(), ok ? "" : " want ",
		    ok ? "" : want);
	if (!ok)
		failures++;
}

static QJsonObject frame(const char *json)
{
	return QJsonDocument::fromJson(QByteArray(json)).object();
}

int main()
{
	eq("span 45 s", silence_span(45), "45 s");
	eq("span 60 s", silence_span(60), "60 s");
	eq("span 61 s rounds up", silence_span(61), "2 min");
	eq("span 120 s", silence_span(120), "2 min");
	eq("span 0.4 s", silence_span(0.4), "1 s");
	eq("span 1 hour", silence_span(3600), "1 hour");
	eq("span 2 hours", silence_span(7200), "2 hours");
	eq("span 3599 s", silence_span(3599), "60 min");

	Silence s;
	// Today's frame: it will pause.
	eq("pause warning",
	   s.onFrame(frame(R"({"type":"recording.silence","transcriptionId":"t","silentS":90,"pausesInS":30})")),
	   "No speech for 2 min. Pausing in 30 s.");
	eq("other frames say nothing", s.onFrame(frame(R"({"type":"recording.state","state":"live"})")), "");
	eq("ended without a known limit", s.endedText(), "Stopped: no speech for a long time.");

	// It will end: the limit from what was silent plus what is left.
	s.reset();
	eq("end warning",
	   s.onFrame(frame(R"({"type":"recording.silence","silentS":3480,"endsInS":120})")), "No speech: ends in 2 min.");
	eq("ended after the end warning", s.endedText(), "Stopped: no speech for 1 hour.");
	eq("end warning, last seconds", s.onFrame(frame(R"({"type":"recording.silence","silentS":3555,"endsInS":45})")),
	   "No speech: ends in 45 s.");
	eq("the limit holds", s.endedText(), "Stopped: no speech for 1 hour.");

	// A frame that says the limit wins.
	s.reset();
	s.onFrame(frame(R"({"type":"recording.state","state":"ended","reason":"max_silence","maxSilenceS":120})"));
	eq("limit from any frame", s.endedText(), "Stopped: no speech for 2 min.");
	s.reset();
	eq("reset forgets it", s.endedText(), "Stopped: no speech for a long time.");

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
