#pragma once

#include <QJsonObject>
#include <QString>

// What the dock says about silence on a live transcription: VocalStack
// pauses it, or ends it (reason "max_silence"), after a while with nobody
// speaking. Pure, so it can be tested (tests/silence-test.cpp).
class Silence {
public:
	// A new session.
	void reset() { limitS = 0; }
	// Any frame: keeps the silence limit when one says it. A
	// recording.silence frame returns its status line; others, "".
	QString onFrame(const QJsonObject &frame);
	// The session ended for silence (reason "max_silence").
	QString endedText() const;

private:
	int limitS = 0;
};

// "45 s" up to 60 s, else whole minutes rounded up ("2 min"); "1 hour" and
// "N hours" for whole hours.
QString silence_span(double seconds);
