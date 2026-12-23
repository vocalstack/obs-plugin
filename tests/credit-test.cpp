// The credit warning's rule and words (src/credit.cpp). Run with tests/run.sh.
#include "../src/credit.hpp"

#include <QJsonDocument>
#include <climits>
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
static void check(bool ok, const char *what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}
static QJsonObject json(const char *text)
{
	return QJsonDocument::fromJson(text).object();
}

using K = CreditText::Kind;
using T = CreditText::Tone;

// GET /v1/billing on Pay as you go at $6 an hour live: `balance` dollars,
// `running` transcriptions.
static QJsonObject payg(double balance, int running = 1)
{
	QJsonObject b = json(R"({"enabled": true, "plan": {"id": "payg", "name": "Pay as you go", "kind": "prepaid"},
		"rates": {"filePerHour": 3, "livePerHour": 6, "minimumSeconds": 60},
		"belowZeroLimitOn": false, "inBelowZero": false, "canStart": true, "canStartLive": true,
		"startBlockLive": null, "autoTopUp": {"enabled": false, "available": false, "threshold": null, "last": null},
		"card": null, "pendingPayment": null})");
	b.insert("balance", balance);
	b.insert("limitsUsage", QJsonObject{{"running", running}});
	return b;
}
// The same on Premium: the captions run on below zero.
static QJsonObject premium(double balance)
{
	QJsonObject b = payg(balance);
	b.insert("plan", QJsonObject{{"id", "premium"}, {"name", "Premium"}, {"kind", "subscription"}});
	b.insert("belowZeroLimitOn", true);
	b.insert("inBelowZero", balance < 0);
	return b;
}
static QJsonObject with(QJsonObject b, const char *key, const QJsonValue &value)
{
	b.insert(key, value);
	return b;
}
static QJsonObject noCredit(QJsonObject b)
{
	b.insert("canStartLive", false);
	b.insert("startBlockLive", "no_credit");
	return b;
}
static QJsonObject autoTopUp(QJsonObject b, double threshold, bool declined = false)
{
	b.insert("autoTopUp", QJsonObject{{"enabled", true}, {"available", true}, {"threshold", threshold}});
	b.insert("card", QJsonObject{{"brand", "visa"}, {"last4", "4242"}, {"declined", declined}});
	return b;
}

static const CreditWorkspace STUDIO{"Studio North", false};
static const CreditWorkspace PERSONAL{QString(), true};
static const qint64 T0 = 1800000000000LL;
static const int TWO_HOURS = 7200;

int main()
{
	// The forecast: the balance at the live rate, less the time it has been
	// spent from since it was read.
	check(credit_seconds_left(1, 6, 0) == 600, "$1 at $6 an hour is 600 s");
	check(credit_seconds_left(8, 6, 0) == 4800, "$8 at $6 an hour is 1 h 20 min");
	check(credit_seconds_left(1, 6, 30000) == 570, "30 s after the read, 30 s less");
	check(credit_seconds_left(1, 6, 900000) == 0, "never below nothing");
	check(credit_seconds_left(-0.5, 6, 0) == 0, "a balance under zero covers nothing");
	check(credit_seconds_left(5, 0, 0) == -1, "no live rate, no forecast");
	eq(credit_about(4800), "about 1 h 20 min");
	eq(credit_about(4859), "about 1 h 20 min");
	eq(credit_about(7200), "about 2 h");
	eq(credit_about(3900), "about 1 h 5 min");
	eq(credit_about(599), "about 9 min");
	eq(credit_about(600), "about 10 min");
	eq(credit_about(119), "about 1 min");
	eq(credit_about(20), "about 1 min");

	// The links: billing pages name the workspace, the keys page does not.
	const QString app = "https://app.vocalstack.com", ws = "01a27965-b113-7fd2-907c-512d9e6351cd";
	eq(credit_link(app, CreditText::AddCredit, ws),
	   "https://app.vocalstack.com/billing?open=topup&workspace=01a27965-b113-7fd2-907c-512d9e6351cd");
	eq(credit_link(app, CreditText::GetPremium, ws),
	   "https://app.vocalstack.com/billing?open=premium&workspace=01a27965-b113-7fd2-907c-512d9e6351cd");
	eq(credit_link(app, CreditText::OpenBilling, ws),
	   "https://app.vocalstack.com/billing?workspace=01a27965-b113-7fd2-907c-512d9e6351cd");
	eq(credit_link(app, CreditText::AddCredit, QString()), "https://app.vocalstack.com/billing?open=topup");
	eq(credit_link(app, CreditText::OpenBilling, QString()), "https://app.vocalstack.com/billing");
	eq(credit_link(app, CreditText::ApiKeys, ws), "https://app.vocalstack.com/developers/keys");
	eq(credit_link(app, CreditText::TalkToUs, ws), "");
	eq(credit_link(app, CreditText::AddCredit, "a b&c"), "https://app.vocalstack.com/billing?open=topup&workspace=a%20b%26c");

	// Before Start, Pay as you go: the credit covers less than the longest
	// session.
	{
		Credit c;
		check(c.idle(TWO_HOURS, STUDIO).empty(), "nothing read, nothing said");
		c.onBilling(200, payg(8), T0);
		CreditText t = c.idle(TWO_HOURS, STUDIO);
		check(t.kind == K::CoversLess && t.tone == T::Info, "covers less than the longest session: a note");
		eq(t.line1, "Your credit covers about 1 h 20 min of captions.");
		eq(t.line2, "Add credit to Studio North.");
		check(t.buttons == (CreditText::AddCredit | CreditText::GetPremium), "Add credit and Get Premium");
		eq(c.idle(TWO_HOURS, PERSONAL).line2, "Add credit to your personal workspace.");
		eq(c.idle(TWO_HOURS, CreditWorkspace()).line2, "");
		// Idle, the balance is not spent: read again an hour later, the same.
		c.onBilling(200, payg(8), T0 + 3600000);
		check(!c.rose(), "the same balance an hour later: it did not rise");
		eq(c.idle(TWO_HOURS, STUDIO).line1, "Your credit covers about 1 h 20 min of captions.");
		check(c.idle(4800, STUDIO).empty(), "covers the longest session: nothing");
		check(c.idle(0, STUDIO).empty(), "longest session not known: nothing");
		c.onBilling(200, payg(12), T0 + 3601000);
		check(c.idle(TWO_HOURS, STUDIO).empty(), "covers the longest session: nothing");
		check(c.rose(), "the balance rose");
	}
	// Not enough to start.
	{
		Credit c;
		c.onBilling(200, noCredit(payg(0.02)), T0);
		CreditText t = c.idle(TWO_HOURS, STUDIO);
		check(t.kind == K::NotEnough && t.tone == T::Warn, "no credit, Pay as you go");
		eq(t.line1, "Not enough credit to start captions.");
		eq(t.line2, "Add credit to Studio North.");
		check(t.buttons == (CreditText::AddCredit | CreditText::GetPremium), "Add credit and Get Premium");
		c.onBilling(200, noCredit(premium(-3)), T0);
		t = c.idle(28800, STUDIO);
		check(t.kind == K::UsedUp, "no credit, a plan that runs on below zero");
		eq(t.line1, "Your credit is used up");
		eq(t.line2, "New captions need credit. Add credit to Studio North.");
		check(t.buttons == CreditText::AddCredit, "Premium: Add credit alone");
		// Premium with credit that covers less than its longest session:
		// nothing stops at zero, nothing said.
		c.onBilling(200, premium(2), T0);
		check(c.idle(28800, STUDIO).empty(), "Premium with a little credit: nothing");
		// The sentence follows belowZeroLimitOn, not the plan: just off
		// Premium, the limit is held for a while.
		c.onBilling(200, noCredit(with(payg(-1), "belowZeroLimitOn", true)), T0);
		t = c.idle(TWO_HOURS, STUDIO);
		check(t.kind == K::UsedUp && t.buttons == (CreditText::AddCredit | CreditText::GetPremium),
		      "a held limit on Pay as you go: Premium's words, Pay as you go's buttons");
		// Nothing left, and something else is what holds a start back:
		// not enough all the same, never "covers about 1 min".
		QJsonObject busy = payg(0);
		busy.insert("canStartLive", false);
		busy.insert("startBlockLive", "concurrency");
		c.onBilling(200, busy, T0);
		t = c.idle(TWO_HOURS, STUDIO);
		check(t.kind == K::NotEnough && t.tone == T::Warn, "balance 0, a start blocked for another reason: not enough");
		eq(t.line1, "Not enough credit to start captions.");
		eq(t.line2, "Add credit to Studio North.");
		check(t.buttons == (CreditText::AddCredit | CreditText::GetPremium), "Add credit and Get Premium");
		check(c.idle(0, STUDIO).kind == K::NotEnough, "whatever the longest session is");
		c.onBilling(200, payg(0.001), T0);
		check(c.idle(TWO_HOURS, STUDIO).kind == K::NotEnough, "under a second of credit: not enough");
		c.onBilling(200, payg(0.02), T0);
		eq(c.idle(TWO_HOURS, STUDIO).line1, "Your credit covers about 1 min of captions.");
		c.onBilling(200, autoTopUp(busy, 5), T0);
		check(c.idle(TWO_HOURS, STUDIO).empty(), "balance 0 on its first read under auto top-up's threshold: nothing yet");
	}
	// Nothing to say.
	{
		Credit c;
		c.onBilling(403, json(R"({"code": "forbidden"})"), T0);
		c.sessionLive(T0);
		check(c.denied() && !c.known(), "403: billing may not be read");
		check(c.idle(TWO_HOURS, STUDIO).empty() && c.live(T0, 0, STUDIO).empty(), "403: nothing");
		c.reset();
		c.onBilling(200, json(R"({"enabled": false, "balance": 0, "plan": null, "rates": null})"), T0);
		c.sessionLive(T0);
		check(c.idle(TWO_HOURS, STUDIO).empty() && c.live(T0, 0, STUDIO).empty(), "enabled false: nothing");
		c.reset();
		QJsonObject free = payg(0);
		free.insert("rates", QJsonObject{{"filePerHour", 0}, {"livePerHour", 0}});
		c.onBilling(200, noCredit(free), T0);
		c.sessionLive(T0);
		check(c.idle(TWO_HOURS, STUDIO).empty() && c.live(T0, 0, STUDIO).empty(), "both rates 0: nothing");
		// What was read stays when the network fails.
		c.reset();
		c.onBilling(200, payg(8), T0);
		c.onBilling(0, QJsonObject(), T0 + 1000);
		c.onBilling(503, QJsonObject(), T0 + 2000);
		check(c.known() && !c.idle(TWO_HOURS, STUDIO).empty(), "no answer: what was read stays");
		c.onBilling(403, QJsonObject(), T0 + 3000);
		check(c.idle(TWO_HOURS, STUDIO).empty(), "then a 403: nothing");
	}

	// While captions run, Pay as you go, alone: 600 s amber, 60 s red.
	{
		Credit c;
		c.onBilling(200, payg(2), T0); // 1200 s
		c.sessionLive(T0);
		check(c.live(T0, 0, STUDIO).empty(), "20 min left: nothing");
		check(c.live(T0 + 599000, 0, STUDIO).empty(), "601 s left: nothing");
		CreditText t = c.live(T0 + 600000, 0, STUDIO);
		check(t.kind == K::StopsIn && t.tone == T::Warn && t.urgent(), "600 s left: amber");
		eq(t.line1, "Captions stop in about 10 min");
		eq(t.line2, "Your credit is running out. Add credit to Studio North.");
		check(t.buttons == (CreditText::AddCredit | CreditText::GetPremium), "Add credit and Get Premium");
		eq(c.live(T0 + 601000, 0, STUDIO).line1, "Captions stop in about 9 min");
		eq(c.live(T0 + 1139000, 0, STUDIO).line1, "Captions stop in about 1 min");
		check(c.live(T0 + 1139000, 0, STUDIO).kind == K::StopsIn, "61 s left: still amber");
		t = c.live(T0 + 1140000, 0, STUDIO);
		check(t.kind == K::AboutToStop && t.tone == T::Error && t.urgent(), "60 s left: red");
		eq(t.line1, "Captions are about to stop");
		eq(t.line2, "Your credit is almost used up. Add credit to Studio North.");
		check(c.live(T0 + 1300000, 0, STUDIO).kind == K::AboutToStop, "past zero, until VocalStack stops them: red");
	}
	// The age of the read: each later read is 60 s older money, and the
	// earliest forecast holds, so the minutes never go back up.
	{
		Credit c;
		c.sessionLive(T0);
		c.onBilling(200, payg(1.5), T0); // 900 s from T0
		eq(c.live(T0 + 400000, 0, STUDIO).line1, "Captions stop in about 8 min");
		// A read that caught an older pass forecasts a later end: not taken.
		c.onBilling(200, payg(0.9), T0 + 400000); // 540 s from then: T0 + 940 s
		eq(c.live(T0 + 400000, 0, STUDIO).line1, "Captions stop in about 8 min");
		// One just after a pass forecasts an earlier end: taken.
		c.onBilling(200, payg(0.7), T0 + 460000); // 420 s from then: T0 + 880 s
		eq(c.live(T0 + 460000, 0, STUDIO).line1, "Captions stop in about 7 min");
		eq(c.live(T0 + 520000, 0, STUDIO).line1, "Captions stop in about 6 min");
		// A balance read before the captions ran is spent from when they did.
		Credit d;
		d.onBilling(200, payg(1), T0 - 30000);
		d.sessionLive(T0);
		eq(d.live(T0, 0, STUDIO).line1, "Captions stop in about 10 min");
		eq(d.live(T0 + 90000, 0, STUDIO).line1, "Captions stop in about 8 min");
	}
	// A balance read long before the captions ran is not forecast from:
	// read at sign-in, credit added since, and the read at Start failed.
	{
		Credit c;
		c.onBilling(200, payg(0.5), T0 - 3600000);
		c.sessionStarting();
		c.onBilling(0, QJsonObject(), T0 - 500);
		c.sessionLive(T0);
		check(c.live(T0, 0, STUDIO).empty(), "an hour-old balance at go-live: nothing, not amber");
		check(c.live(T0 + 59000, 0, STUDIO).empty(), "nor until a read comes");
		c.onBilling(200, payg(20.4), T0 + 60000);
		check(c.live(T0 + 60000, 0, STUDIO).empty(), "the first read while live: credit was added, nothing");
		// The same, and the first read finds it as low as it was.
		Credit low;
		low.onBilling(200, payg(0.5), T0 - 3600000);
		low.sessionLive(T0);
		check(low.live(T0 + 59000, 0, STUDIO).empty(), "an hour-old balance: nothing");
		low.onBilling(200, payg(0.45), T0 + 60000); // 270 s from then
		const CreditText t = low.live(T0 + 60000, 0, STUDIO);
		check(t.kind == K::StopsIn, "the first read while live: still low, said from it");
		eq(t.line1, "Captions stop in about 4 min");
		// Three passes old at go-live is still believed; older is not.
		Credit fresh, stale;
		fresh.onBilling(200, payg(1), T0 - 3 * CREDIT_PASS_S * 1000);
		fresh.sessionLive(T0);
		check(fresh.live(T0, 0, STUDIO).kind == K::StopsIn, "read three passes before go-live: forecast from");
		stale.onBilling(200, payg(1), T0 - 3 * CREDIT_PASS_S * 1000 - 1);
		stale.sessionLive(T0);
		check(stale.live(T0, 0, STUDIO).empty(), "read longer before: not");
	}
	// Audio VocalStack never heard is never billed. $3.00 at $6 an hour
	// pays for 1800 s; the stream drops from 600 s to 900 s, so the balance
	// really ends at 2100 s. Read 5 s after each pass; none answers in the gap.
	{
		Credit c;
		c.onBilling(200, payg(3), T0 - 2000);
		c.sessionLive(T0);
		int audio = 0; // seconds billed as of the last pass
		for (int s = 60; s <= 2040; s += 60) {
			const bool gap = s > 600 && s <= 900;
			if (!gap)
				audio += 60;
			const qint64 now = T0 + (s + 5) * 1000LL;
			if (gap)
				c.onBilling(0, QJsonObject(), now);
			else
				c.onBilling(200, payg((1800 - audio) / 600.0), now);
			const CreditText t = c.live(now, 0, STUDIO);
			// A second after, and half a minute: clear of a minute's edge.
			const CreditText soon = c.live(now + 30000, 0, STUDIO);
			if (s == 600)
				check(t.empty(), "before the gap, 1195 s left: nothing");
			if (s == 900)
				check(t.empty(), "at the gap's end, nothing read in it: nothing");
			if (s == 1200) {
				// 895 s of credit are left. The forecast of before the
				// gap (1800 s) would say "about 9 min" here.
				check(t.empty(), "1205 s in, 15 min of credit left: nothing");
				check(soon.empty(), "nor half a minute later");
			}
			if (s == 1380)
				check(soon.empty(), "1415 s in: nothing yet");
			if (s == 1440) {
				check(soon.kind == K::StopsIn, "1475 s in, 625 s of credit left: amber");
				eq(soon.line1, "Captions stop in about 9 min");
			}
			if (s == 1920)
				check(soon.kind == K::StopsIn, "1955 s in, 145 s left: still amber");
			if (s == 1980) {
				check(soon.kind == K::AboutToStop, "2015 s in, 85 s left: red");
				// Red for the last two minutes, not for the last six.
				check(c.live(T0 + 1800000, 0, STUDIO).kind == K::StopsIn, "and it was not red at 1800 s");
			}
		}
		// The same with every read answered: the balance stands still in
		// the gap, and each read moves the end a pass later.
		Credit r;
		r.onBilling(200, payg(3), T0 - 2000);
		r.sessionLive(T0);
		audio = 0;
		for (int s = 60; s <= 1200; s += 60) {
			if (!(s > 600 && s <= 900))
				audio += 60;
			r.onBilling(200, payg((1800 - audio) / 600.0), T0 + (s + 5) * 1000LL);
		}
		check(r.live(T0 + 1205000, 0, STUDIO).empty() && r.live(T0 + 1235000, 0, STUDIO).empty(),
		      "reads answered in the gap: nothing at 1205 s either");
		check(r.live(T0 + 1475000, 0, STUDIO).kind == K::StopsIn, "and amber at 1475 s");
	}
	// The forecast's end passed, nothing was read since, and the captions
	// still run: after three passes it was wrong, and nothing is said.
	{
		Credit c;
		c.onBilling(200, payg(1), T0); // 600 s
		c.sessionLive(T0);
		for (int s = 60; s <= 840; s += 60)
			c.onBilling(0, QJsonObject(), T0 + s * 1000LL);
		check(c.live(T0 + 300000, 0, STUDIO).kind == K::StopsIn, "no read answers: the warning from the last one");
		check(c.live(T0 + 600000, 0, STUDIO).kind == K::AboutToStop, "at its end: red");
		check(c.live(T0 + 779000, 0, STUDIO).kind == K::AboutToStop, "179 s past its end: still red");
		check(c.live(T0 + 780000, 0, STUDIO).empty(), "three passes past it, the captions still running: dropped");
		check(c.live(T0 + 781000, 0, STUDIO).empty() && c.live(T0 + 3600000, 0, STUDIO).empty(), "and it stays so");
		c.onBilling(503, QJsonObject(), T0 + 840000);
		check(c.live(T0 + 840000, 0, STUDIO).empty(), "a read that fails says nothing");
		c.onBilling(200, payg(0.5), T0 + 900000); // 300 s from then
		eq(c.live(T0 + 930000, 0, STUDIO).line1, "Captions stop in about 4 min");
		// While reads answer, a balance that stays at zero stays red.
		Credit z;
		z.sessionLive(T0);
		for (int s = 0; s <= 600; s += 60) {
			z.onBilling(200, payg(0), T0 + s * 1000LL);
			if (z.live(T0 + s * 1000LL + 59000, 0, STUDIO).kind != K::AboutToStop)
				check(false, "read at zero each pass: red throughout");
		}
		check(z.live(T0 + 659000, 0, STUDIO).kind == K::AboutToStop, "read at zero each pass: red throughout");
	}
	// The silence rule: the session's own length limit comes first.
	{
		Credit c;
		c.onBilling(200, payg(1), T0); // 600 s
		c.sessionLive(T0);
		check(c.live(T0, 600, STUDIO).empty(), "the session ends when the credit does: its own warning says so");
		check(c.live(T0, 300, STUDIO).empty(), "the session ends first: nothing");
		check(c.live(T0 + 550000, 30, STUDIO).empty(), "even in the last minute");
		check(c.live(T0, 601, STUDIO).kind == K::StopsIn, "the credit ends first: said");
		check(c.live(T0, 0, STUDIO).kind == K::StopsIn, "no length limit known: said");
		check(c.live(T0, -30, STUDIO).kind == K::StopsIn, "a length limit already past, as not known: said");
		check(c.live(T0 + 550000, -30, STUDIO).kind == K::AboutToStop, "and in the last minute");
	}
	// Other transcriptions are counted as running: no minutes, since what
	// they spend of this balance is not known. The colour is this session's
	// own forecast, as when it runs alone: 600 s amber, 60 s red.
	{
		Credit c;
		c.onBilling(200, payg(2, 2), T0); // 1200 s at this session's rate
		c.sessionLive(T0);
		check(c.live(T0, 0, STUDIO).empty(), "running 2, 20 min left: nothing");
		check(c.live(T0 + 599000, 0, STUDIO).empty(), "running 2, 601 s left: nothing");
		CreditText t = c.live(T0 + 600000, 0, STUDIO);
		check(t.kind == K::Shared && t.tone == T::Warn && t.urgent(), "running 2, 600 s left: amber");
		eq(t.line1, "Credit is running low");
		eq(t.line2, "Other transcriptions are running, so the time left is unknown. Add credit to Studio North.");
		check(t.buttons == (CreditText::AddCredit | CreditText::GetPremium), "the same buttons");
		check(!t.line1.contains("min") && !t.line2.contains("min"), "no minutes");
		t = c.live(T0 + 1139000, 0, STUDIO);
		check(t.kind == K::Shared && t.tone == T::Warn, "running 2, 61 s left: still amber");
		eq(t.line1, "Credit is running low");
		t = c.live(T0 + 1140000, 0, STUDIO);
		check(t.kind == K::Shared && t.tone == T::Error && t.urgent(), "running 2, 60 s left: red");
		eq(t.line1, "Captions are about to stop");
		eq(t.line2, "Other transcriptions are running, so the time left is unknown. Add credit to Studio North.");
		check(t.buttons == (CreditText::AddCredit | CreditText::GetPremium), "the same buttons");
		check(!t.line1.contains("min") && !t.line2.contains("min"), "no minutes");
		check(c.live(T0 + 1300000, 0, STUDIO).tone == T::Error, "past zero: red");
		check(c.live(T0 + 900000, 1200, STUDIO).kind == K::Shared, "the credit ends before the session's length: said");
		check(c.live(T0 + 900000, 300, STUDIO).empty(), "the session's length ends first: nothing");
		// Alone again: the minutes. Counted again: none.
		c.onBilling(200, payg(0.9, 1), T0 + 660000);
		t = c.live(T0 + 690000, 0, STUDIO);
		check(t.kind == K::StopsIn, "alone again: the minutes");
		eq(t.line1, "Captions stop in about 8 min");
		c.onBilling(200, payg(0.8, 3), T0 + 720000);
		check(c.live(T0 + 720000, 0, STUDIO).kind == K::Shared, "running 3: no minutes again");
		c.onBilling(200, payg(0.05, 3), T0 + 780000);
		t = c.live(T0 + 780000, 0, STUDIO);
		check(t.kind == K::Shared && t.tone == T::Error, "running 3, within 60 s: red");
		eq(t.line1, "Captions are about to stop");
		// The count of 0 or 1 is this session alone.
		c.onBilling(200, payg(0.04, 0), T0 + 785000);
		check(c.live(T0 + 785000, 0, STUDIO).kind == K::AboutToStop, "running 0: as alone");
	}
	// Auto top-up.
	{
		Credit c;
		c.onBilling(200, autoTopUp(payg(1), 0.5), T0);
		c.sessionLive(T0);
		check(c.live(T0 + 300000, 0, STUDIO).empty(), "healthy auto top-up, 5 min left: nothing");
		check(c.idle(TWO_HOURS, STUDIO).empty(), "healthy auto top-up, before Start: nothing");
		// Under its threshold on one read: the charge is on its way.
		c.onBilling(200, autoTopUp(payg(0.4), 0.5), T0 + 360000);
		check(c.live(T0 + 360000, 0, STUDIO).empty(), "under the threshold on one read: nothing yet");
		c.onBilling(200, autoTopUp(payg(0.395), 0.5), T0 + 365000);
		check(c.live(T0 + 365000, 0, STUDIO).empty(), "and 5 s later: still nothing");
		// Still under it a pass later: it did not add credit.
		c.onBilling(200, autoTopUp(payg(0.3), 0.5), T0 + 420000);
		CreditText t = c.live(T0 + 420000, 0, STUDIO);
		check(t.kind == K::StopsIn, "under the threshold a pass apart: the plan's warning");
		eq(t.line1, "Captions stop in about 3 min");
		eq(t.line2, "Your credit is running out. Auto top-up has not added credit yet. Add credit to Studio North.");
		check(t.buttons == (CreditText::AddCredit | CreditText::GetPremium | CreditText::OpenBilling),
		      "and Open billing");
		// It lands: said once, then nothing.
		c.onBilling(200, autoTopUp(payg(10.3), 0.5), T0 + 480000);
		t = c.live(T0 + 480000, 0, STUDIO);
		check(t.kind == K::Added && t.tone == T::Info && t.buttons == 0, "credit added");
		eq(t.line1, "Credit added");
		eq(t.line2, "Captions keep running.");
		c.onBilling(200, autoTopUp(payg(10.2), 0.5), T0 + 540000);
		check(c.live(T0 + 540000, 0, STUDIO).empty(), "then cleared");

		// A declined card: said at once.
		Credit d;
		d.onBilling(200, autoTopUp(payg(1), 2, true), T0);
		d.sessionLive(T0);
		t = d.live(T0 + 60000, 0, STUDIO);
		check(t.kind == K::StopsIn, "card declined: the plan's warning");
		eq(t.line2, "Your credit is running out. Your card was declined. Add credit to Studio North.");
		check(t.buttons & CreditText::OpenBilling, "and Open billing");
		d.onBilling(200, autoTopUp(payg(30), 2, true), T0 + 61000);
		check(d.live(T0 + 61000, 0, STUDIO).kind == K::Added, "credit added by hand");
		d.onBilling(200, autoTopUp(payg(30), 2, true), T0 + 121000);
		check(d.live(T0 + 121000, 0, STUDIO).empty(), "card declined, credit far from used up: nothing");
		// No credit to start on while auto top-up is on.
		Credit e;
		e.onBilling(200, noCredit(autoTopUp(payg(0), 2)), T0);
		eq(e.idle(TWO_HOURS, STUDIO).line1, "Not enough credit to start captions.");
		eq(e.idle(TWO_HOURS, STUDIO).line2, "Auto top-up has not added credit yet. Add credit to Studio North.");
	}
	// Premium never counts down.
	{
		Credit c;
		c.onBilling(200, premium(0.05), T0);
		c.sessionLive(T0);
		check(c.live(T0, 0, STUDIO).empty(), "Premium, 30 s of credit: nothing");
		check(c.live(T0 + 3600000, 0, STUDIO).empty(), "an hour later, unread: nothing");
		c.onBilling(200, premium(-0.05), T0 + 60000);
		CreditText t = c.live(T0 + 60000, 0, STUDIO);
		check(t.kind == K::BelowZero && t.tone == T::Info && !t.urgent(), "below zero: a note, never amber");
		eq(t.line1, "Your credit is used up");
		eq(t.line2, "Captions keep running below zero up to your plan's limit. A new start needs credit. "
			    "Add credit to Studio North.");
		check(t.buttons == CreditText::AddCredit, "Add credit alone");
		for (int s = 60; s <= 36000; s += 600) {
			const CreditText later = c.live(T0 + qint64(s) * 1000, 0, STUDIO);
			if (later.kind != K::BelowZero)
				check(false, "Premium: never a countdown");
		}
		// A plan billed by hand: Talk to us, and no workspace to pay into.
		c.onBilling(200, with(premium(-1), "plan", QJsonObject{{"id", "enterprise"}, {"name", "Enterprise"}, {"kind", "custom"}}),
			    T0 + 120000);
		t = c.live(T0 + 120000, 0, STUDIO);
		check(t.kind == K::BelowZero && t.buttons == CreditText::TalkToUs, "billed by hand: Talk to us");
		eq(t.line2, "Captions keep running below zero up to your plan's limit. A new start needs credit.");
		// A plan kind this version does not know.
		c.onBilling(200, with(premium(-1), "plan", QJsonObject{{"id", "x"}, {"name", "X"}, {"kind", "new"}}), T0 + 180000);
		check(c.live(T0 + 180000, 0, STUDIO).buttons == CreditText::OpenBilling, "unknown plan: Open billing");
	}
	// A payment on its way: the countdown stays.
	{
		Credit c;
		c.onBilling(200, payg(1), T0);
		c.sessionLive(T0);
		c.onBilling(200, with(payg(0.9), "pendingPayment", QJsonObject{{"amount", 10}, {"kind", "topup"}}), T0 + 60000);
		CreditText t = c.live(T0 + 60000, 0, STUDIO);
		check(t.kind == K::StopsIn && t.tone == T::Warn, "payment pending: still amber");
		eq(t.line1, "Captions stop in about 9 min");
		eq(t.line2, "A payment for Studio North is still being processed.");
		check(t.buttons == (CreditText::AddCredit | CreditText::GetPremium), "the buttons stay");
		eq(c.live(T0 + 60000, 0, PERSONAL).line2,
		   "A payment for your personal workspace is still being processed.");
		eq(c.live(T0 + 60000, 0, CreditWorkspace()).line2, "Your payment is still being processed.");
		// A plan billed by hand has no button that adds credit: no workspace.
		c.onBilling(200,
			    with(with(payg(0.8), "pendingPayment", QJsonObject{{"amount", 10}}), "plan",
				 QJsonObject{{"kind", "custom"}}),
			    T0 + 120000);
		t = c.live(T0 + 120000, 0, STUDIO);
		check(t.buttons == CreditText::TalkToUs, "billed by hand: Talk to us");
		eq(t.line2, "Your payment is still being processed.");
	}
	// A 403 while a warning shows: nothing is said from what was read before.
	{
		Credit c;
		c.onBilling(200, payg(1), T0);
		c.sessionLive(T0);
		check(c.live(T0 + 60000, 0, STUDIO).kind == K::StopsIn, "a warning shows");
		c.onBilling(403, json(R"({"code": "forbidden"})"), T0 + 120000);
		check(c.denied() && !c.known(), "then a 403");
		check(c.live(T0 + 120000, 0, STUDIO).empty(), "the warning goes");
		check(c.live(T0 + 590000, 0, STUDIO).empty() && c.live(T0 + 700000, 0, STUDIO).empty(),
		      "and does not come back from the balance read before");
		c.onBilling(0, QJsonObject(), T0 + 180000);
		check(c.denied() && c.live(T0 + 180000, 0, STUDIO).empty(), "a read that fails after it: still nothing");
		c.onBilling(200, payg(0.5), T0 + 240000); // 300 s from then
		check(!c.denied() && !c.rose(), "readable again");
		eq(c.live(T0 + 270000, 0, STUDIO).line1, "Captions stop in about 4 min");
	}
	// The plan changes while captions run.
	{
		// To Premium while the warning shows, with the credit it brings.
		Credit c;
		c.onBilling(200, payg(1), T0);
		c.sessionLive(T0);
		check(c.live(T0 + 60000, 0, STUDIO).kind == K::StopsIn, "Pay as you go: the countdown");
		c.onBilling(200, premium(30.9), T0 + 120000);
		CreditText t = c.live(T0 + 120000, 0, STUDIO);
		check(t.kind == K::Added && t.tone == T::Info, "to Premium, with its credit: credit added");
		c.onBilling(200, premium(30.8), T0 + 180000);
		check(c.live(T0 + 180000, 0, STUDIO).empty() && c.live(T0 + 36000000, 0, STUDIO).empty(),
		      "then nothing: Premium never counts down");
		// To Premium with no more credit than there was.
		Credit same;
		same.onBilling(200, payg(1), T0);
		same.sessionLive(T0);
		check(same.live(T0 + 500000, 0, STUDIO).kind == K::StopsIn, "Pay as you go: the countdown");
		same.onBilling(200, premium(0.2), T0 + 510000);
		check(same.live(T0 + 510000, 0, STUDIO).empty() && same.live(T0 + 3600000, 0, STUDIO).empty(),
		      "to Premium: the countdown is over, nothing stops at zero");
		same.onBilling(200, premium(-0.1), T0 + 720000);
		check(same.live(T0 + 720000, 0, STUDIO).kind == K::BelowZero, "below zero there: Premium's note");
		// Off Premium, its limit gone: counted down from the read that says so.
		Credit off;
		off.onBilling(200, premium(0.5), T0);
		off.sessionLive(T0);
		check(off.live(T0 + 3600000, 0, STUDIO).empty(), "Premium: nothing");
		off.onBilling(200, with(payg(0.45), "belowZeroLimitOn", true), T0 + 3600000);
		check(off.live(T0 + 3600000, 0, STUDIO).empty(), "off Premium, its limit held for a while: still nothing");
		off.onBilling(200, payg(0.4), T0 + 3660000); // 240 s from then
		t = off.live(T0 + 3690000, 0, STUDIO);
		check(t.kind == K::StopsIn && t.tone == T::Warn, "the limit gone: the countdown, from this read");
		eq(t.line1, "Captions stop in about 3 min");
		check(t.buttons == (CreditText::AddCredit | CreditText::GetPremium), "Pay as you go's buttons");
		// Below zero when the limit goes: nothing is left to count.
		Credit under;
		under.onBilling(200, premium(-0.5), T0);
		under.sessionLive(T0);
		check(under.live(T0, 0, STUDIO).kind == K::BelowZero, "Premium below zero: its note");
		under.onBilling(200, payg(-0.5), T0 + 60000);
		t = under.live(T0 + 60000, 0, STUDIO);
		check(t.kind == K::AboutToStop && t.tone == T::Error, "the limit gone, below zero: about to stop");
	}
	// Balance 0 and under it while captions run, where they stop at zero.
	{
		Credit c;
		c.sessionLive(T0);
		c.onBilling(200, payg(0), T0 + 1000);
		CreditText t = c.live(T0 + 1000, 0, STUDIO);
		check(t.kind == K::AboutToStop && t.tone == T::Error && t.urgent(), "balance 0 while live: about to stop");
		eq(t.line1, "Captions are about to stop");
		eq(t.line2, "Your credit is almost used up. Add credit to Studio North.");
		c.onBilling(200, noCredit(payg(-0.25)), T0 + 61000);
		t = c.live(T0 + 61000, 0, STUDIO);
		check(t.kind == K::AboutToStop && t.tone == T::Error, "a balance under zero: the same");
		check(!t.line1.contains("0.25") && !t.line2.contains("0.25"), "never an amount");
		check(c.live(T0 + 61000, 10, STUDIO).kind == K::AboutToStop, "the session's length ends in 10 s: the credit is first");
		Credit start;
		start.onBilling(200, noCredit(payg(-0.25)), T0 - 1000);
		start.sessionLive(T0);
		check(start.live(T0, 0, STUDIO).kind == K::AboutToStop, "under zero as they go live: about to stop");
	}
	// Live audio costs nothing and a file does: billed, and nothing to count.
	{
		QJsonObject b = payg(0.5);
		b.insert("rates", QJsonObject{{"filePerHour", 3}, {"livePerHour", 0}});
		Credit c;
		c.onBilling(200, b, T0);
		check(c.facts().billed(), "live rate 0, file rate 3: billed");
		check(c.idle(TWO_HOURS, STUDIO).empty(), "before Start: nothing covers less");
		c.sessionLive(T0);
		check(c.live(T0, 0, STUDIO).empty() && c.live(T0 + 36000000, 0, STUDIO).empty(), "while live: no countdown");
		b.insert("balance", 0);
		c.onBilling(200, b, T0 + 60000);
		check(c.live(T0 + 60000, 0, STUDIO).empty(), "balance 0 at a live rate of 0: nothing stops");
		c.sessionOver();
		check(c.idle(TWO_HOURS, STUDIO).empty(), "nor is anything said before Start");
		c.onBilling(200, noCredit(b), T0 + 120000);
		check(c.idle(TWO_HOURS, STUDIO).kind == K::NotEnough, "unless VocalStack says a start needs credit");
	}
	// A very large balance: capped, nothing overflows, nothing is said.
	{
		check(credit_seconds_left(1e15, 6, 0) == INT_MAX, "a very large balance: as many seconds as there are");
		check(credit_seconds_left(1e15, 6, 3600000) == INT_MAX, "and an hour later");
		check(credit_seconds_left(1e300, 0.01, 0) == INT_MAX, "larger still");
		Credit c;
		c.onBilling(200, payg(1e15), T0);
		check(c.idle(TWO_HOURS, STUDIO).empty(), "before Start: nothing");
		c.sessionLive(T0);
		check(c.live(T0, 0, STUDIO).empty() && c.live(T0, TWO_HOURS, STUDIO).empty(), "while live: nothing");
		check(c.live(T0 + 86400000LL * 365, 0, STUDIO).empty(), "a year on: nothing");
		c.onBilling(200, payg(1e15, 2), T0 + 60000);
		check(c.live(T0 + 60000, 0, STUDIO).empty(), "with others running: nothing");
		c.onBilling(200, payg(0.9), T0 + 120000); // 540 s from then
		eq(c.live(T0 + 150000, 0, STUDIO).line1, "Captions stop in about 8 min");
	}
	// Amounts sent as strings are read as the numbers they are.
	{
		QJsonObject b = payg(0);
		b.insert("balance", "1.50");
		b.insert("rates", QJsonObject{{"filePerHour", "3.00"}, {"livePerHour", "6.00"}});
		b.insert("autoTopUp", QJsonObject{{"enabled", false}, {"available", true}, {"threshold", "5.00"}});
		const CreditFacts f = CreditFacts::from(b);
		check(f.balance == 1.5 && f.livePerHour == 6 && f.filePerHour == 3, "balance and rates as strings");
		check(f.hasThreshold && f.threshold == 5, "auto top-up's threshold as a string");
		Credit c;
		c.onBilling(200, b, T0);
		eq(c.idle(TWO_HOURS, STUDIO).line1, "Your credit covers about 15 min of captions.");
		c.sessionLive(T0);
		check(c.live(T0 + 299000, 0, STUDIO).empty(), "601 s left: nothing");
		eq(c.live(T0 + 330000, 0, STUDIO).line1, "Captions stop in about 9 min");
		b.insert("balance", "-0.10");
		c.onBilling(200, b, T0 + 360000);
		check(c.live(T0 + 360000, 0, STUDIO).kind == K::AboutToStop, "a balance under zero as a string");
		b.insert("balance", "21.50");
		c.onBilling(200, b, T0 + 365000);
		check(c.rose() && c.live(T0 + 365000, 0, STUDIO).kind == K::Added, "and one that rose");
	}

	// After VocalStack stopped the captions.
	{
		Credit c;
		c.onBilling(200, payg(0.01), T0);
		c.sessionLive(T0);
		c.sessionOver();
		c.stopped("out_of_credit", T0 + 60000);
		CreditText t = c.idle(TWO_HOURS, STUDIO);
		// The last read, from before the stop, said a start would work: not
		// "credit added".
		check(t.kind == K::StoppedCredit && t.tone == T::Warn, "out of credit, Pay as you go");
		eq(t.line1, "Captions stopped: your credit ran out.");
		eq(t.line2, "Transcript saved. Add credit to Studio North to start again.");
		check(t.buttons == (CreditText::AddCredit | CreditText::GetPremium), "Add credit and Get Premium");
		eq(c.idle(TWO_HOURS, PERSONAL).line2, "Transcript saved. Add credit to your personal workspace to start again.");
		eq(c.idle(TWO_HOURS, CreditWorkspace()).line2, "Transcript saved. Add credit to start again.");
		c.onBilling(200, noCredit(payg(0)), T0 + 61000);
		check(c.idle(TWO_HOURS, STUDIO).kind == K::StoppedCredit, "read since: still out of credit");
		c.onBilling(200, with(noCredit(payg(0)), "pendingPayment", QJsonObject{{"amount", 10}}), T0 + 66000);
		eq(c.idle(TWO_HOURS, STUDIO).line2,
		   "Transcript saved. A payment for Studio North is still being processed.");
		c.onBilling(200, payg(20), T0 + 71000);
		t = c.idle(TWO_HOURS, STUDIO);
		check(t.kind == K::AddedAfterStop && t.tone == T::Info && t.buttons == 0, "credit added: Start works again");
		eq(t.line1, "Credit added.");
		eq(t.line2, "");
		c.sessionStarting();
		check(c.idle(TWO_HOURS, STUDIO).empty(), "the next Start: over");

		c.onBilling(200, noCredit(premium(-20)), T0);
		c.stopped("out_of_credit", T0 + 1000);
		t = c.idle(28800, STUDIO);
		check(t.kind == K::StoppedLimit, "out of credit, the limit below zero reached");
		eq(t.line1, "Captions stopped: your balance reached your plan's limit below zero.");
		eq(t.line2, "Transcript saved. Add credit to Studio North to start again.");
		check(t.buttons == CreditText::AddCredit, "Add credit");
		check(!t.line1.contains("20") && !t.line2.contains("20"), "never an amount");
		c.onBilling(200, noCredit(with(premium(-500), "plan", QJsonObject{{"kind", "custom"}})), T0 + 2000);
		t = c.idle(28800, STUDIO);
		check(t.kind == K::StoppedLimit && t.buttons == CreditText::TalkToUs, "billed by hand: Talk to us");
		eq(t.line2, "Transcript saved.");
		c.clearNotice();
		check(c.idle(28800, STUDIO).kind == K::UsedUp, "dismissed: what a start needs stays said");

		Credit unread;
		unread.onBilling(403, QJsonObject(), T0);
		unread.stopped("out_of_credit", T0 + 1000);
		t = unread.idle(TWO_HOURS, STUDIO);
		check(t.kind == K::StoppedUnread && t.buttons == CreditText::OpenBilling, "out of credit, billing unreadable");
		eq(t.line1, "Captions stopped: this workspace is out of credit.");
		eq(t.line2, "Transcript saved.");

		Credit cap;
		cap.onBilling(200, payg(50), T0);
		cap.stopped("usage_cap_reached", T0 + 1000);
		t = cap.idle(TWO_HOURS, STUDIO);
		check(t.kind == K::StoppedCap && t.buttons == CreditText::ApiKeys, "the key's usage cap");
		eq(t.line1, "Captions stopped: this API key reached its usage cap.");
		eq(t.line2, "Raise the cap or use another key.");
		cap.onBilling(200, payg(50), T0 + 2000);
		check(cap.idle(TWO_HOURS, STUDIO).kind == K::StoppedCap, "credit does not lift a key's cap");
	}
	// A start VocalStack refused.
	{
		Credit c;
		c.onBilling(200, payg(8), T0);
		c.startRefused("insufficient_credit", T0 + 1000);
		CreditText t = c.idle(TWO_HOURS, STUDIO);
		check(t.kind == K::NotEnough && t.buttons == (CreditText::AddCredit | CreditText::GetPremium),
		      "refused for credit: the plan's buttons");
		eq(t.line1, "Not enough credit to start captions.");
		c.onBilling(200, payg(8), T0 + 2000);
		check(c.idle(TWO_HOURS, STUDIO).kind == K::CoversLess, "read since, a start would work: no longer said");
		Credit unread;
		unread.startRefused("insufficient_credit", T0);
		t = unread.idle(TWO_HOURS, STUDIO);
		check(t.kind == K::NotEnough && t.buttons == CreditText::OpenBilling, "refused, billing unreadable: Open billing");
		eq(t.line2, "");
		Credit cap;
		cap.onBilling(200, payg(50), T0);
		cap.startRefused("usage_cap_reached", T0);
		t = cap.idle(TWO_HOURS, STUDIO);
		check(t.kind == K::KeyCapped && t.buttons == CreditText::ApiKeys, "refused at the key's usage cap");
		eq(t.line1, "This API key reached its usage cap.");
		eq(t.line2, "Raise the cap or use another key.");
		cap.sessionStarting();
		check(cap.idle(TWO_HOURS, STUDIO).empty(), "the next Start: over");
	}

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
