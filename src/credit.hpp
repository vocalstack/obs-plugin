#pragma once

#include <QJsonObject>
#include <QString>

// The dock's words about the workspace's credit: before Start when it
// would not cover a session, while captions run when it is about to run
// out, and after VocalStack stopped them for it. Never shown in the stream.
//
// The rule rests on how VocalStack bills. Every CREDIT_PASS_S it prices
// what is running and stores the balance, which GET /v1/billing returns:
// the balance read already counts the running session up to the last
// pass. The same pass stops every live session of the workspace once the
// balance is at or under what its plan allows: zero, or on a plan that
// runs on below zero (`belowZeroLimitOn`) a limit whose amount is never
// sent, and never shown here. Every sentence is chosen by that flag,
// never by the plan's name.

// Seconds between two of VocalStack's billing passes.
constexpr int CREDIT_PASS_S = 60;
// The warning's two lead times, VocalStack's own for the length warning
// (recording.expiring: 10 min and 1 min before).
constexpr int CREDIT_WARN_S = 600, CREDIT_LAST_S = 60;
// The billing passes after which what is held is no longer believed: a
// balance read this long before the captions ran is not forecast from,
// and a forecast this far past its end while they still run was wrong.
constexpr int CREDIT_STALE_PASSES = 3;

struct CreditText {
	enum class Kind {
		None,
		// Before Start.
		CoversLess, // the credit covers less than the plan's longest session
		NotEnough,  // a start would be refused (or was)
		UsedUp,     // the same, on a plan that runs on below zero
		KeyCapped,  // a start was refused at the API key's usage cap
		// While captions run.
		StopsIn,     // within CREDIT_WARN_S, with the minutes left
		AboutToStop, // within CREDIT_LAST_S
		Shared,      // the same two, other transcriptions running too: no minutes
		BelowZero,   // running on below zero: nothing stops soon
		Added,       // credit arrived while a warning showed
		// After VocalStack stopped the captions.
		StoppedCredit, // the credit ran out
		StoppedLimit,  // the balance reached the plan's limit below zero
		StoppedUnread, // out of credit, and billing cannot be read
		StoppedCap,    // the API key reached its usage cap
		AddedAfterStop, // credit arrived since: Start works again
	};
	enum class Tone { Info, Warn, Error };
	// The buttons under the words, as flags.
	enum Button { AddCredit = 1, GetPremium = 2, TalkToUs = 4, OpenBilling = 8, ApiKeys = 16 };

	Kind kind = Kind::None;
	Tone tone = Tone::Info;
	QString line1, line2;
	int buttons = 0;

	bool empty() const { return kind == Kind::None; }
	// A warning that captions are about to stop: the start row takes its
	// colour, and OBS's window asks for attention.
	bool urgent() const { return kind == Kind::StopsIn || kind == Kind::AboutToStop || kind == Kind::Shared; }
};

// The workspace the key belongs to, named beside Add credit: a browser
// may have another workspace open.
struct CreditWorkspace {
	QString name;
	bool personal = false;
};

// GET /v1/billing, as far as the dock reads it.
struct CreditFacts {
	// False when this server does not bill.
	bool enabled = false;
	// Dollars; below zero while a plan that runs on below zero does.
	double balance = 0;
	// Dollars an hour of live audio, and of a file.
	double livePerHour = 0, filePerHour = 0;
	bool belowZeroLimitOn = false, inBelowZero = false;
	// Whether a live transcription would start now, and whether credit is
	// what refuses it (`startBlockLive` "no_credit").
	bool canStartLive = true, noCredit = false;
	// Transcriptions running now (`limitsUsage.running`).
	int running = 0;
	// Auto top-up: on, able to charge (a saved card), and the balance under
	// which it charges.
	bool autoTopUp = false, autoTopUpAvailable = false, hasThreshold = false;
	double threshold = 0;
	// The last automatic charge on the card was declined.
	bool cardDeclined = false;
	// A payment taken by the provider that has not landed yet.
	bool pendingPayment = false;
	// "prepaid" (Pay as you go), "subscription" (Premium) or "custom" (a
	// plan billed by hand).
	QString planKind;

	static CreditFacts from(const QJsonObject &billing);
	// There is something to say: the server bills, and a rate is above 0.
	bool billed() const { return enabled && (livePerHour > 0 || filePerHour > 0); }
};

// The forecast, for a balance that stops at zero: the seconds of captions
// the balance pays for at the live rate, less the `ageMs` it has been
// spent from since it was read. -1 when the live rate is not above 0.
// One function on purpose: VocalStack will serve this number itself, and
// the dock should then take that instead.
int credit_seconds_left(double balance, double livePerHour, qint64 ageMs);
// "about 1 h 20 min", "about 9 min", "about 1 min": whole minutes, rounded
// down, never less than one.
QString credit_about(int seconds);
// The Dashboard page a button opens. Billing pages name the workspace
// (`workspace`: its id from GET /v1/me), so credit is never added to
// another one the browser had open. Empty for Talk to us, which is the
// dock's own Support page.
QString credit_link(const QString &appBase, CreditText::Button button, const QString &workspaceId);

// What the dock says about the credit, from each answer of GET /v1/billing
// and where the session is.
class Credit {
public:
	// Another key or workspace: nothing is known.
	void reset();
	// An answer of GET /v1/billing, at `nowMs`. 200: its body is what is
	// known now. 403 (a key without `read`, or a person who is not the
	// workspace's owner): nothing is said. Anything else (the network, a
	// 5xx): what was read before stays.
	void onBilling(int status, const QJsonObject &body, qint64 nowMs);
	// The last answer was a 403.
	bool denied() const { return refusedRead; }
	// A readable answer is held.
	bool known() const { return have; }
	// The balance rose with the last answer.
	bool rose() const { return up; }
	const CreditFacts &facts() const { return f; }

	// Start was pressed: what the last session left to say is over.
	void sessionStarting();
	// Captions went live at `nowMs`: the balance is spent from now.
	void sessionLive(qint64 nowMs);
	// They no longer run.
	void sessionOver();
	// VocalStack refused the start with `code` ("insufficient_credit",
	// "usage_cap_reached"): said before Start until the next one.
	void startRefused(const QString &code, qint64 nowMs);
	// VocalStack stopped the captions with `reason` ("out_of_credit",
	// "usage_cap_reached"): said until the next Start, or dismissed.
	void stopped(const QString &reason, qint64 nowMs);
	// The stop or the refusal was dismissed.
	void clearNotice();
	bool hasNotice() const { return !stopReason.isEmpty() || !refusedCode.isEmpty(); }

	// While idle: why the captions stopped or did not start, else what the
	// credit covers when that is less than `longestS`, the plan's longest
	// session (0: not known, nothing is said of it).
	CreditText idle(int longestS, const CreditWorkspace &where) const;
	// While captions run. `sessionLeftS`: the seconds until the session's
	// own length limit (0 or less: not known). The warning shows only when
	// the credit ends before that limit, which has its own warning.
	CreditText live(qint64 nowMs, int sessionLeftS, const CreditWorkspace &where);

private:
	CreditFacts f;
	bool have = false, refusedRead = false, up = false;
	qint64 readAtMs = 0;
	// The balance is under auto top-up's threshold since (0: it is not).
	qint64 underSinceMs = 0;
	// While live: when the balance, spent at the live rate, reaches zero.
	// The earliest of the reads' own forecasts since credit was last added
	// (a read just after a pass is the truest), but never more than a pass
	// before the last read's own: VocalStack bills the audio it hears, so
	// time it heard none (a dropped stream) moves the end later.
	qint64 liveSinceMs = 0, endsAtMs = 0;
	bool endKnown = false;
	// A warning showed since credit was last added; credit arrived after one.
	bool warned = false, added = false;
	QString stopReason, refusedCode;
	qint64 stoppedAtMs = 0, refusedAtMs = 0;

	bool autoTopUpStuck() const;
	bool autoTopUpHealthy() const;
	QString autoTopUpLine() const;
	void forecast(qint64 nowMs);
	CreditText ended(const CreditWorkspace &where) const;
	void dress(CreditText &t, const CreditWorkspace &where) const;
};
