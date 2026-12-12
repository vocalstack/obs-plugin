#include "cutoff.hpp"

#include <QCoreApplication>

static QString tr(const char *text)
{
	return QCoreApplication::translate("Cutoff", text);
}

QString cutoff_time(int secondsLeft)
{
	const int s = qMax(1, secondsLeft);
	if (s > 60)
		return tr("%1 min").arg((s + 59) / 60);
	return tr("%1 s").arg(s);
}

QString session_length(int seconds)
{
	// No translator is loaded: each form is its own string.
	if (seconds > 0 && seconds % 3600 == 0) {
		const int h = seconds / 3600;
		return h == 1 ? tr("1 hour") : tr("%1 hours").arg(h);
	}
	const int m = (seconds + 59) / 60;
	return m == 1 ? tr("1 minute") : tr("%1 minutes").arg(m);
}

CutoffText cutoff_warning(int secondsLeft, int limitS, const QString &plan, int upgradeLimitS)
{
	CutoffText t;
	t.line1 = tr("Captions stop in %1").arg(cutoff_time(secondsLeft));
	if (upgradeLimitS > 0) {
		t.line2 = tr("Upgrade now and they run to %1.").arg(session_length(upgradeLimitS));
		t.button = CutoffText::Button::Upgrade;
	} else if (limitS <= 0) {
		// A bare frame (an older server): no length to say.
	} else if (!plan.isEmpty()) {
		t.line2 = tr("%1 ends at %2.").arg(plan, session_length(limitS));
	} else {
		t.line2 = tr("Live sessions end at %1.").arg(session_length(limitS));
	}
	return t;
}

CutoffText cutoff_extended(int limitS, const QString &plan)
{
	CutoffText t;
	t.extended = true;
	t.line1 = tr("Captions run up to %1").arg(session_length(limitS));
	t.line2 = plan.isEmpty() ? QString() : tr("You're on %1 now.").arg(plan);
	return t;
}

CutoffText cutoff_ended(int limitS, bool byPlan, const QString &plan, int upgradeLimitS, bool talkToUs)
{
	CutoffText t;
	if (limitS <= 0)
		t.line1 = tr("Captions stopped at your plan's limit.");
	else if (!byPlan)
		t.line1 =
			tr("Captions stopped at %1, the length set for this transcription.").arg(session_length(limitS));
	else if (!plan.isEmpty())
		t.line1 =
			tr("Captions stopped at %1, the longest live session on %2.").arg(session_length(limitS), plan);
	else
		t.line1 = tr("Captions stopped at %1, the longest live session your plan allows.")
				  .arg(session_length(limitS));
	t.line2 = upgradeLimitS > 0 ? tr("Upgrade and they run to %1.").arg(session_length(upgradeLimitS))
				    : tr("Transcript saved. Start again to go on.");
	t.button = upgradeLimitS > 0 ? CutoffText::Button::Upgrade
		   : talkToUs        ? CutoffText::Button::TalkToUs
				     : CutoffText::Button::None;
	return t;
}

void Cutoff::reset()
{
	*this = Cutoff();
}

// No plan names matched: a day or more is the longest there is.
bool Cutoff::longest() const
{
	return limitS >= 86400;
}

bool Cutoff::onFrame(const QJsonObject &f, qint64 nowMs)
{
	const QString type = f.value("type").toString();
	if (type == "recording.expiring") {
		endsAtMs = nowMs + qint64(f.value("endsInS").toDouble() * 1000.0);
		limitS = f.value("limitS").toInt(limitS);
		byPlan = f.value("byPlan").toBool(true);
		// Owner only; a later frame without them keeps what was said.
		plan = f.value("planName").toString(plan);
		upgradePlan = f.value("upgradePlan").toString(upgradePlan);
		upgradeLimitS = f.value("upgradeLimitS").toInt(upgradeLimitS);
		upgradeExtends = f.value("upgradeExtends").toBool(upgradeExtends);
		extended = false;
		return true;
	}
	if (type == "recording.extended") {
		endsAtMs = 0;
		limitS = f.value("limitS").toInt(limitS);
		plan = f.value("planName").toString(plan);
		// The new plan's own upgrade, if any, comes with its next warning.
		upgradePlan.clear();
		upgradeLimitS = 0;
		upgradeExtends = false;
		extended = true;
		return true;
	}
	return false;
}

CutoffText Cutoff::live(qint64 nowMs) const
{
	if (extended)
		return cutoff_extended(limitS, plan);
	if (!endsAtMs)
		return CutoffText();
	const int left = int(qMax<qint64>(1, (endsAtMs - nowMs + 999) / 1000));
	if (!byPlan) {
		// A length the person chose: no upsell, no plan.
		CutoffText t = cutoff_warning(left, limitS, QString(), 0);
		t.line2.clear();
		return t;
	}
	const int upgrade = upgradeExtends && !upgradePlan.isEmpty() ? upgradeLimitS : 0;
	CutoffText t = cutoff_warning(left, limitS, longest() ? QString() : plan, upgrade);
	t.upgradePlan = upgradePlan;
	return t;
}

CutoffText Cutoff::ended(int fallbackLimitS) const
{
	const int limit = limitS > 0 ? limitS : fallbackLimitS;
	if (!byPlan)
		return cutoff_ended(limit, false, QString(), 0, false);
	// As the extension: an upgrade on offer, else "Need longer? Talk to
	// us" below a day, else nothing.
	const int upgrade = (upgradeExtends || !upgradePlan.isEmpty()) && upgradeLimitS > 0 ? upgradeLimitS : 0;
	// A day or more: the plan's end is said without its name, as the warning does.
	const bool day = limit >= 86400;
	CutoffText t = cutoff_ended(limit, true, day ? QString() : plan, upgrade, upgrade <= 0 && limit > 0 && !day);
	t.upgradePlan = upgradePlan;
	return t;
}
