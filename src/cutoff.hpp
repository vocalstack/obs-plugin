#pragma once

#include <QJsonObject>
#include <QString>

// The live card's words when a transcription nears or reaches its plan's
// longest session (Alex's copy, 2026-12-05). Never shown in the stream.
// Lengths come from VocalStack's frames, never written in here.
struct CutoffText {
	enum class Button { None, Upgrade, TalkToUs };
	QString line1, line2;
	Button button = Button::None;
	// The plan Upgrade offers ("Premium").
	QString upgradePlan;
	// Good news (an upgrade moved the end), not a warning.
	bool extended = false;
};

// "9 min" (whole minutes, rounded up) while more than 60 s are left, then
// "60 s" … "1 s".
QString cutoff_time(int secondsLeft);
// "2 hours", "1 hour", "24 hours"; "90 minutes" for a length that is not
// whole hours.
QString session_length(int seconds);

// Nearing the cut. `upgradeLimitS` > 0: an upgrade (to `upgradePlan`) makes
// this session run to that length, so the card offers it. Else the plan's
// own end is said: "<plan> ends at 8 hours.", or with no plan name "Live
// sessions end at 24 hours."
CutoffText cutoff_warning(int secondsLeft, int limitS, const QString &plan, int upgradeLimitS);
// An upgrade landed while live: this session now runs to `limitS`.
CutoffText cutoff_extended(int limitS, const QString &plan);
// Stopped at the cut, and why: the plan's longest live session (on `plan`,
// when it is named) or a length set for this transcription (`byPlan`
// false). `upgradeLimitS` > 0 offers the upgrade and what it runs to; else
// `talkToUs` offers to talk about longer sessions.
CutoffText cutoff_ended(int limitS, bool byPlan, const QString &plan, int upgradeLimitS, bool talkToUs);

// What the live card says about the cut, from VocalStack's frames on the
// subscribe socket: recording.expiring (10 min and 1 min before, or late
// with the real time left), recording.extended (an upgrade moved the end),
// and recording.state ended with reason "max_duration" (the cut).
class Cutoff {
public:
	// A new session: nothing to say.
	void reset();
	// One frame; true when it was one of these.
	bool onFrame(const QJsonObject &frame, qint64 nowMs);
	// While live: the countdown, or the extended lines; empty line1 when
	// there is nothing to say.
	CutoffText live(qint64 nowMs) const;
	// A warning said the cut is about now (within 15 s).
	bool cutDue(qint64 nowMs) const { return endsAtMs > 0 && nowMs >= endsAtMs - 15000; }
	// The seconds until the cut a warning told of; -1 when none has.
	int leftS(qint64 nowMs) const { return endsAtMs > 0 ? int(qMax<qint64>(0, (endsAtMs - nowMs) / 1000)) : -1; }
	// After the cut at the plan's (or the chosen) length.
	CutoffText ended(int fallbackLimitS) const;

private:
	qint64 endsAtMs = 0;
	int limitS = 0, upgradeLimitS = 0;
	bool byPlan = true, upgradeExtends = false, extended = false;
	QString plan, upgradePlan;
	// A day or more: the plan's end is said without its name, and nothing
	// longer is offered.
	bool longest() const;
};
