#include "credit.hpp"

#include <QCoreApplication>
#include <QStringList>
#include <QUrl>

#include <climits>

static QString tr(const char *text)
{
	return QCoreApplication::translate("Credit", text);
}

// An amount: dollars as a number (a string is read too).
static double money(const QJsonValue &v)
{
	return v.isString() ? v.toString().toDouble() : v.toDouble();
}

CreditFacts CreditFacts::from(const QJsonObject &b)
{
	CreditFacts f;
	f.enabled = b.value("enabled").toBool();
	f.balance = money(b.value("balance"));
	const QJsonObject rates = b.value("rates").toObject();
	f.livePerHour = money(rates.value("livePerHour"));
	f.filePerHour = money(rates.value("filePerHour"));
	f.belowZeroLimitOn = b.value("belowZeroLimitOn").toBool();
	f.inBelowZero = b.value("inBelowZero").toBool();
	f.canStartLive = b.value("canStartLive").toBool(true);
	f.noCredit = b.value("startBlockLive").toString() == QLatin1String("no_credit");
	f.running = b.value("limitsUsage").toObject().value("running").toInt();
	const QJsonObject top = b.value("autoTopUp").toObject();
	f.autoTopUp = top.value("enabled").toBool();
	f.autoTopUpAvailable = top.value("available").toBool();
	const QJsonValue threshold = top.value("threshold");
	f.hasThreshold = threshold.isDouble() || threshold.isString();
	f.threshold = money(threshold);
	f.cardDeclined = b.value("card").toObject().value("declined").toBool();
	f.pendingPayment = b.value("pendingPayment").isObject();
	f.planKind = b.value("plan").toObject().value("kind").toString();
	return f;
}

int credit_seconds_left(double balance, double livePerHour, qint64 ageMs)
{
	if (!(livePerHour > 0))
		return -1;
	const double s = balance * 3600.0 / livePerHour - double(ageMs) / 1000.0;
	return s <= 0 ? 0 : s >= double(INT_MAX) ? INT_MAX : int(s);
}

QString credit_about(int seconds)
{
	// Short units, the same for every number: no plural form to pick.
	const int m = qMax(1, seconds / 60);
	if (m < 60)
		return tr("about %1 min").arg(m);
	if (m % 60 == 0)
		return tr("about %1 h").arg(m / 60);
	return tr("about %1 h %2 min").arg(m / 60).arg(m % 60);
}

QString credit_link(const QString &appBase, CreditText::Button button, const QString &workspaceId)
{
	QString page;
	switch (button) {
	case CreditText::AddCredit:
		page = QStringLiteral("/billing?open=topup");
		break;
	case CreditText::GetPremium:
		page = QStringLiteral("/billing?open=premium");
		break;
	case CreditText::OpenBilling:
		page = QStringLiteral("/billing");
		break;
	case CreditText::ApiKeys:
		// Keys are listed for the workspace the Dashboard has open.
		return appBase + QStringLiteral("/developers/keys");
	case CreditText::TalkToUs:
		return QString();
	}
	if (!workspaceId.isEmpty())
		page += (page.contains(QLatin1Char('?')) ? QStringLiteral("&workspace=") : QStringLiteral("?workspace=")) +
			QString::fromLatin1(QUrl::toPercentEncoding(workspaceId));
	return appBase + page;
}

// The buttons a plan's credit is added with. A plan billed by hand has no
// checkout: its people talk to us. Premium is offered only from Pay as you
// go, as VocalStack itself offers it.
static int plan_buttons(const QString &kind)
{
	if (kind == QLatin1String("custom"))
		return CreditText::TalkToUs;
	if (kind == QLatin1String("prepaid"))
		return CreditText::AddCredit | CreditText::GetPremium;
	if (kind == QLatin1String("subscription"))
		return CreditText::AddCredit;
	return CreditText::OpenBilling;
}

void Credit::reset()
{
	*this = Credit();
}

void Credit::onBilling(int status, const QJsonObject &body, qint64 nowMs)
{
	up = false;
	if (status == 403) {
		refusedRead = true;
		have = false;
		endKnown = false;
		added = false;
		return;
	}
	if (status != 200)
		return;
	refusedRead = false;
	const double was = f.balance;
	const bool had = have;
	f = CreditFacts::from(body);
	have = true;
	readAtMs = nowMs;
	up = had && f.balance > was + 1e-9;
	const bool under = f.autoTopUp && f.hasThreshold && f.balance < f.threshold;
	if (!under)
		underSinceMs = 0;
	else if (!underSinceMs)
		underSinceMs = nowMs;
	// Said until the next answer.
	added = up && warned;
	if (up)
		warned = false;
	forecast(nowMs);
}

// While live, on a balance that stops at zero: when it gets there.
void Credit::forecast(qint64 nowMs)
{
	const int covers = have && f.billed() && !f.belowZeroLimitOn ? credit_seconds_left(f.balance, f.livePerHour, 0)
								    : -1;
	// A balance read long before the captions ran may not be the balance
	// now (credit added since): the first read while they run says.
	const qint64 pass = qint64(CREDIT_PASS_S) * 1000;
	if (!liveSinceMs || covers < 0 || readAtMs < liveSinceMs - CREDIT_STALE_PASSES * pass) {
		endKnown = false;
		return;
	}
	// A balance read before the captions ran is spent from when they did.
	const qint64 ends = qMax(nowMs, liveSinceMs) + qint64(covers) * 1000;
	// The earliest forecast holds, up to a pass before this read's own: a
	// read is at most a pass old, so one further behind was left there by
	// audio VocalStack never heard, and never billed.
	endsAtMs = endKnown && !up ? qMax(qMin(endsAtMs, ends), ends - pass) : ends;
	endKnown = true;
}

void Credit::sessionStarting()
{
	stopReason.clear();
	refusedCode.clear();
	sessionOver();
}

void Credit::sessionLive(qint64 nowMs)
{
	liveSinceMs = nowMs;
	endKnown = false;
	warned = added = false;
	up = false;
	forecast(nowMs);
}

void Credit::sessionOver()
{
	liveSinceMs = 0;
	endKnown = false;
	warned = added = false;
}

void Credit::startRefused(const QString &code, qint64 nowMs)
{
	refusedCode = code;
	refusedAtMs = nowMs;
}

void Credit::stopped(const QString &reason, qint64 nowMs)
{
	stopReason = reason;
	stoppedAtMs = nowMs;
}

void Credit::clearNotice()
{
	stopReason.clear();
	refusedCode.clear();
}

// Under its threshold on two reads a billing pass apart: the charge that
// pass should have made did not add credit.
bool Credit::autoTopUpStuck() const
{
	return underSinceMs && readAtMs - underSinceMs >= qint64(CREDIT_PASS_S) * 1000;
}

// Auto top-up adds credit before the balance reaches zero: nothing to say.
// Under its threshold on one read only, the charge is still on its way.
bool Credit::autoTopUpHealthy() const
{
	return f.autoTopUp && f.autoTopUpAvailable && f.hasThreshold && !f.cardDeclined && !autoTopUpStuck();
}

// Auto top-up is on and did not do its work: why.
QString Credit::autoTopUpLine() const
{
	if (!f.autoTopUp)
		return QString();
	if (f.cardDeclined)
		return tr("Your card was declined.");
	// With no credit to start on, it has not added any, however long ago
	// the balance was read under its threshold.
	if (autoTopUpStuck() || (f.noCredit && underSinceMs))
		return tr("Auto top-up has not added credit yet.");
	return QString();
}

static QString joined(const QStringList &sentences)
{
	return sentences.join(QLatin1Char(' '));
}

// The plan's buttons, and under the words: why auto top-up did not help,
// a payment on its way, and the workspace the credit is for.
void Credit::dress(CreditText &t, const CreditWorkspace &where) const
{
	using K = CreditText::Kind;
	const bool afterStop = t.kind == K::StoppedCredit || t.kind == K::StoppedLimit;
	t.buttons = plan_buttons(f.planKind);
	QStringList said;
	if (afterStop)
		said << tr("Transcript saved.");
	else if (!t.line2.isEmpty())
		said << t.line2;
	const bool addsCredit = t.buttons & (CreditText::AddCredit | CreditText::GetPremium);
	if (f.pendingPayment) {
		// Not "payment received": it can still fail, and until it lands the
		// balance is what stops the captions. The sentence names the
		// workspace, so no "Add credit to" line follows it.
		if (!afterStop)
			said.clear();
		said << (addsCredit && where.personal ? tr("A payment for your personal workspace is still being processed.")
			 : addsCredit && !where.name.isEmpty()
				 ? tr("A payment for %1 is still being processed.").arg(where.name)
				 : tr("Your payment is still being processed."));
		t.line2 = joined(said);
		return;
	}
	if (const QString topUp = autoTopUpLine(); !topUp.isEmpty()) {
		said << topUp;
		t.buttons |= CreditText::OpenBilling;
	}
	// The workspace, wherever a button adds credit to it.
	if (addsCredit) {
		if (afterStop)
			said << (where.personal	    ? tr("Add credit to your personal workspace to start again.")
				 : where.name.isEmpty() ? tr("Add credit to start again.")
							: tr("Add credit to %1 to start again.").arg(where.name));
		else if (where.personal)
			said << tr("Add credit to your personal workspace.");
		else if (!where.name.isEmpty())
			said << tr("Add credit to %1.").arg(where.name);
	}
	t.line2 = joined(said);
}

CreditText Credit::ended(const CreditWorkspace &where) const
{
	using K = CreditText::Kind;
	CreditText t;
	t.tone = CreditText::Tone::Warn;
	if (stopReason == QLatin1String("usage_cap_reached")) {
		// Our word is the usage cap; a key cannot read its own.
		t.kind = K::StoppedCap;
		t.line1 = tr("Captions stopped: this API key reached its usage cap.");
		t.line2 = tr("Raise the cap or use another key.");
		t.buttons = CreditText::ApiKeys;
		return t;
	}
	if (!have || !f.billed()) {
		t.kind = K::StoppedUnread;
		t.line1 = tr("Captions stopped: this workspace is out of credit.");
		t.line2 = tr("Transcript saved.");
		t.buttons = CreditText::OpenBilling;
		return t;
	}
	// Read since the stop, and a live transcription would start: credit
	// arrived. Nothing starts by itself.
	if (readAtMs > stoppedAtMs && f.canStartLive) {
		t.kind = K::AddedAfterStop;
		t.tone = CreditText::Tone::Info;
		t.line1 = tr("Credit added.");
		return t;
	}
	if (f.belowZeroLimitOn) {
		t.kind = K::StoppedLimit;
		t.line1 = tr("Captions stopped: your balance reached your plan's limit below zero.");
	} else {
		t.kind = K::StoppedCredit;
		t.line1 = tr("Captions stopped: your credit ran out.");
	}
	dress(t, where);
	return t;
}

CreditText Credit::idle(int longestS, const CreditWorkspace &where) const
{
	using K = CreditText::Kind;
	if (!stopReason.isEmpty())
		return ended(where);
	CreditText t;
	if (refusedCode == QLatin1String("usage_cap_reached")) {
		t.kind = K::KeyCapped;
		t.tone = CreditText::Tone::Warn;
		t.line1 = tr("This API key reached its usage cap.");
		t.line2 = tr("Raise the cap or use another key.");
		t.buttons = CreditText::ApiKeys;
		return t;
	}
	// Refused for credit, and no answer since says a start would work now.
	const bool refused = refusedCode == QLatin1String("insufficient_credit") &&
			     !(have && readAtMs > refusedAtMs && f.canStartLive);
	if (!have || !f.billed()) {
		if (refused) {
			t.kind = K::NotEnough;
			t.tone = CreditText::Tone::Warn;
			t.line1 = tr("Not enough credit to start captions.");
			t.buttons = CreditText::OpenBilling;
		}
		return t;
	}
	if (f.noCredit || refused) {
		t.tone = CreditText::Tone::Warn;
		if (f.belowZeroLimitOn) {
			t.kind = K::UsedUp;
			t.line1 = tr("Your credit is used up");
			t.line2 = tr("New captions need credit.");
		} else {
			t.kind = K::NotEnough;
			t.line1 = tr("Not enough credit to start captions.");
		}
	} else if (!f.belowZeroLimitOn && !autoTopUpHealthy()) {
		const int covers = credit_seconds_left(f.balance, f.livePerHour, 0);
		if (covers == 0) {
			// Nothing left, though something else is what refuses a start
			// now (`startBlockLive` names one reason).
			t.kind = K::NotEnough;
			t.tone = CreditText::Tone::Warn;
			t.line1 = tr("Not enough credit to start captions.");
		} else if (covers > 0 && longestS > 0 && covers < longestS) {
			t.kind = K::CoversLess;
			t.line1 = tr("Your credit covers %1 of captions.").arg(credit_about(covers));
		}
	}
	if (!t.empty())
		dress(t, where);
	return t;
}

CreditText Credit::live(qint64 nowMs, int sessionLeftS, const CreditWorkspace &where)
{
	using K = CreditText::Kind;
	CreditText t;
	if (!have || !f.billed())
		return t;
	// Passes after the forecast's end the captions still run, and no read
	// since moved it: VocalStack would have stopped them, so it was wrong.
	// Nothing is said until a read forecasts again.
	if (endKnown && nowMs - endsAtMs >= qint64(CREDIT_STALE_PASSES) * CREDIT_PASS_S * 1000)
		endKnown = false;
	if (f.belowZeroLimitOn) {
		// Never a countdown: nothing stops at zero, and how far below it
		// the captions run is not said.
		if (f.inBelowZero && !autoTopUpHealthy()) {
			t.kind = K::BelowZero;
			t.line1 = tr("Your credit is used up");
			t.line2 = tr("Captions keep running below zero up to your plan's limit. A new start needs credit.");
		}
	} else if (endKnown && !autoTopUpHealthy()) {
		const qint64 leftMs = endsAtMs - nowMs;
		const int left = leftMs <= 0 ? 0 : int(qMin<qint64>(leftMs / 1000, INT_MAX));
		// The session's own length limit comes first: its warning says so.
		const bool lengthFirst = sessionLeftS > 0 && left >= sessionLeftS;
		const bool last = left <= CREDIT_LAST_S;
		if (lengthFirst || left > CREDIT_WARN_S) {
			// Nothing.
		} else if (f.running > 1) {
			// Other transcriptions are counted as running, in any of the
			// person's workspaces and while a recording is still worked on:
			// what they spend of this balance is not known, so no minutes.
			// The colour is this session's own forecast all the same.
			t.kind = K::Shared;
			t.tone = last ? CreditText::Tone::Error : CreditText::Tone::Warn;
			t.line1 = last ? tr("Captions are about to stop") : tr("Credit is running low");
			t.line2 = tr("Other transcriptions are running, so the time left is unknown.");
		} else if (last) {
			t.kind = K::AboutToStop;
			t.tone = CreditText::Tone::Error;
			t.line1 = tr("Captions are about to stop");
			t.line2 = tr("Your credit is almost used up.");
		} else {
			t.kind = K::StopsIn;
			t.tone = CreditText::Tone::Warn;
			t.line1 = tr("Captions stop in %1").arg(credit_about(left));
			t.line2 = tr("Your credit is running out.");
		}
	}
	if (t.empty()) {
		if (added) {
			t.kind = K::Added;
			t.line1 = tr("Credit added");
			t.line2 = tr("Captions keep running.");
		}
		return t;
	}
	warned = true;
	dress(t, where);
	return t;
}
