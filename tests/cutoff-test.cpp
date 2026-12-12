// The cut warning's words (src/cutoff.cpp), as approved. Run with tests/run.sh.
#include "../src/cutoff.hpp"

#include <QJsonDocument>
#include <cstdio>

static int failures = 0;
static void eq(const QString &got, const char *want)
{
	const bool ok = got == QString::fromUtf8(want);
	std::printf("%s \"%s\"%s%s\n", ok ? "ok  " : "FAIL", got.toUtf8().constData(), ok ? "" : " want ",
		    ok ? "" : want);
	if (!ok)
		failures++;
}

int main()
{
	eq(cutoff_time(600), "10 min");
	eq(cutoff_time(599), "10 min");
	eq(cutoff_time(541), "10 min");
	eq(cutoff_time(540), "9 min");
	eq(cutoff_time(90), "2 min");
	eq(cutoff_time(61), "2 min");
	eq(cutoff_time(60), "60 s");
	eq(cutoff_time(45), "45 s");
	eq(cutoff_time(1), "1 s");
	eq(cutoff_time(0), "1 s");
	eq(session_length(7200), "2 hours");
	eq(session_length(3600), "1 hour");
	eq(session_length(28800), "8 hours");
	eq(session_length(86400), "24 hours");
	eq(session_length(5400), "90 minutes");

	// Pay as you go: 2 h, Premium runs it to 8 h.
	CutoffText w = cutoff_warning(540, 7200, "Pay as you go", 28800);
	eq(w.line1, "Captions stop in 9 min");
	eq(w.line2, "Upgrade now and they run to 8 hours.");
	std::printf("%s upgrade button\n", w.button == CutoffText::Button::Upgrade ? "ok  " : (failures++, "FAIL"));
	eq(cutoff_warning(45, 7200, "Pay as you go", 28800).line1, "Captions stop in 45 s");
	CutoffText x = cutoff_extended(28800, "Premium");
	eq(x.line1, "Captions run up to 8 hours");
	eq(x.line2, "You're on Premium now.");
	CutoffText e = cutoff_ended(7200, true, "Pay as you go", 28800, false);
	eq(e.line1, "Captions stopped at 2 hours, the longest live session on Pay as you go.");
	eq(e.line2, "Upgrade and they run to 8 hours.");
	std::printf("%s ended: upgrade button\n", e.button == CutoffText::Button::Upgrade ? "ok  " : (failures++, "FAIL"));

	// Premium and Enterprise.
	eq(cutoff_warning(540, 28800, "Premium", 0).line2, "Premium ends at 8 hours.");
	eq(cutoff_warning(540, 86400, QString(), 0).line2, "Live sessions end at 24 hours.");
	CutoffText pe = cutoff_ended(28800, true, "Premium", 0, true);
	eq(pe.line1, "Captions stopped at 8 hours, the longest live session on Premium.");
	eq(pe.line2, "Transcript saved. Start again to go on.");
	std::printf("%s Premium ended: talk to us\n", pe.button == CutoffText::Button::TalkToUs ? "ok  " : (failures++, "FAIL"));
	std::printf("%s Enterprise ended: no button\n",
		    cutoff_ended(86400, true, QString(), 0, false).button == CutoffText::Button::None
			    ? "ok  "
			    : (failures++, "FAIL"));

	// The frames, as the server sends them.
	auto frame = [](const char *json) { return QJsonDocument::fromJson(QByteArray(json)).object(); };
	auto yes = [](const char *what, bool ok) {
		std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
		if (!ok)
			failures++;
	};
	Cutoff c;
	yes("nothing before a frame", c.live(0).line1.isEmpty());
	yes("other frames are not its own", !c.onFrame(frame(R"({"type":"recording.silence","silentS":5})"), 0));
	yes("expiring is its own",
	    c.onFrame(frame(R"({"type":"recording.expiring","transcriptionId":"t","endsInS":600,"limitS":7200,"byPlan":true,"planName":"Pay as you go","upgradePlan":"Premium","upgradeLimitS":28800,"upgradeExtends":true})"),
		      1000000));
	eq(c.live(1000000).line1, "Captions stop in 10 min");
	eq(c.live(1000000 + 60000).line1, "Captions stop in 9 min");
	eq(c.live(1000000 + 555500).line1, "Captions stop in 45 s");
	eq(c.live(1000000 + 700000).line1, "Captions stop in 1 s"); // past the end, before the cut lands
	CutoffText w2 = c.live(1000000);
	eq(w2.line2, "Upgrade now and they run to 8 hours.");
	eq(w2.upgradePlan, "Premium");
	yes("PAYG warning offers the upgrade", w2.button == CutoffText::Button::Upgrade);
	// The 1-minute frame, without the owner's fields: what was said stays.
	c.onFrame(frame(R"({"type":"recording.expiring","endsInS":60,"limitS":7200,"byPlan":true})"), 2000000);
	eq(c.live(2000000).line1, "Captions stop in 60 s");
	eq(c.live(2000000).line2, "Upgrade now and they run to 8 hours.");
	// Cut at the cap.
	CutoffText ce = c.ended(0);
	eq(ce.line1, "Captions stopped at 2 hours, the longest live session on Pay as you go.");
	eq(ce.line2, "Upgrade and they run to 8 hours.");
	yes("PAYG ended offers the upgrade", ce.button == CutoffText::Button::Upgrade && ce.upgradePlan == "Premium");
	// Upgraded while live.
	yes("extended is its own",
	    c.onFrame(frame(R"({"type":"recording.extended","transcriptionId":"t","endsInS":21000,"limitS":28800,"planName":"Premium"})"), 2100000));
	eq(c.live(2100000).line1, "Captions run up to 8 hours");
	eq(c.live(2100000).line2, "You're on Premium now.");
	yes("extended: no button", c.live(2100000).button == CutoffText::Button::None);
	yes("extended: good news", c.live(2100000).extended && !w2.extended);
	// Its own warning later: Premium's end, no upsell.
	c.onFrame(frame(R"({"type":"recording.expiring","endsInS":600,"limitS":28800,"byPlan":true,"planName":"Premium"})"), 3000000);
	eq(c.live(3000000).line1, "Captions stop in 10 min");
	eq(c.live(3000000).line2, "Premium ends at 8 hours.");
	yes("Premium warning: no button", c.live(3000000).button == CutoffText::Button::None);
	yes("Premium ended: talk to us", c.ended(0).button == CutoffText::Button::TalkToUs);
	eq(c.ended(0).line1, "Captions stopped at 8 hours, the longest live session on Premium.");
	eq(c.ended(0).line2, "Transcript saved. Start again to go on.");

	// Enterprise.
	c.reset();
	yes("reset: nothing", c.live(0).line1.isEmpty());
	c.onFrame(frame(R"({"type":"recording.expiring","endsInS":600,"limitS":86400,"byPlan":true,"planName":"Enterprise"})"), 0);
	eq(c.live(0).line2, "Live sessions end at 24 hours.");
	yes("Enterprise ended: no button", c.ended(0).button == CutoffText::Button::None);

	// A length the person chose: no plan, no upsell.
	c.reset();
	c.onFrame(frame(R"({"type":"recording.expiring","endsInS":600,"limitS":5400,"byPlan":false})"), 0);
	eq(c.live(0).line1, "Captions stop in 10 min");
	eq(c.live(0).line2, "");
	yes("chosen length: no button", c.live(0).button == CutoffText::Button::None);
	eq(c.ended(0).line1, "Captions stopped at 90 minutes, the length set for this transcription.");
	yes("chosen length ended: no button", c.ended(0).button == CutoffText::Button::None);

	// Cut with no warning seen (joined after it): the length from settings.
	c.reset();
	eq(c.ended(7200).line1, "Captions stopped at 2 hours, the longest live session your plan allows.");

	// A bare frame, as an older server sends it: no length, no plan.
	c.reset();
	yes("bare expiring is its own", c.onFrame(frame(R"({"type":"recording.expiring","transcriptionId":"t","endsInS":300})"), 0));
	eq(c.live(0).line1, "Captions stop in 5 min");
	eq(c.live(0).line2, "");
	yes("bare: no button", c.live(0).button == CutoffText::Button::None);
	eq(c.ended(0).line1, "Captions stopped at your plan's limit.");
	yes("bare ended, unknown length: no link", c.ended(0).button == CutoffText::Button::None);
	eq(c.ended(7200).line1, "Captions stopped at 2 hours, the longest live session your plan allows.");
	eq(cutoff_warning(300, 0, "Premium", 0).line2, "");

	// The ended rule, by fields and length, not plan names.
	c.reset();
	c.onFrame(frame(R"({"type":"recording.expiring","endsInS":60,"limitS":7200,"byPlan":true,"upgradePlan":"Premium","upgradeLimitS":28800,"upgradeExtends":true})"), 0);
	yes("ended: upgrade on offer -> Upgrade", c.ended(0).button == CutoffText::Button::Upgrade);
	c.reset();
	c.onFrame(frame(R"({"type":"recording.expiring","endsInS":60,"limitS":28800,"byPlan":true,"planName":"Some plan"})"), 0);
	yes("ended: under a day, no upgrade -> Talk to us", c.ended(0).button == CutoffText::Button::TalkToUs);
	c.reset();
	c.onFrame(frame(R"({"type":"recording.expiring","endsInS":60,"limitS":7200,"byPlan":true})"), 0);
	yes("ended: under a day, no owner fields -> Talk to us", c.ended(0).button == CutoffText::Button::TalkToUs);
	c.reset();
	c.onFrame(frame(R"({"type":"recording.expiring","endsInS":60,"limitS":86400,"byPlan":true,"planName":"Premium"})"), 0);
	yes("ended: a day -> no link", c.ended(0).button == CutoffText::Button::None);
	eq(c.live(0).line2, "Live sessions end at 24 hours.");
	c.reset();
	c.onFrame(frame(R"({"type":"recording.expiring","endsInS":60,"limitS":172800,"byPlan":true,"planName":"Custom"})"), 0);
	yes("ended: over a day -> no link", c.ended(0).button == CutoffText::Button::None);
	c.reset();
	yes("ended: no warning, under a day -> Talk to us", c.ended(7200).button == CutoffText::Button::TalkToUs);
	yes("ended: no warning, unknown length -> no link", c.ended(0).button == CutoffText::Button::None);
	eq(c.ended(0).line1, "Captions stopped at your plan's limit.");

	// A day or more: the plan is not named, nothing is offered.
	c.reset();
	c.onFrame(
		frame(R"({"type":"recording.expiring","endsInS":60,"limitS":86400,"byPlan":true,"planName":"Enterprise"})"),
		0);
	eq(c.ended(0).line1, "Captions stopped at 24 hours, the longest live session your plan allows.");
	// Owner fields missing (not the owner's key): the plan is not named.
	c.reset();
	c.onFrame(frame(R"({"type":"recording.expiring","endsInS":60,"limitS":7200,"byPlan":true})"), 0);
	eq(c.ended(0).line1, "Captions stopped at 2 hours, the longest live session your plan allows.");
	eq(c.ended(0).line2, "Transcript saved. Start again to go on.");

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
