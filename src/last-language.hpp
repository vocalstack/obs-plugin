#pragma once

#include <QJsonValue>
#include <QString>

#include <functional>

// The spoken language follows the person's last finished OBS transcription
// (GET /v1/me lastLanguage: the language picked, or detected on Auto). A
// language set by hand, Auto included, holds until the next one finishes.
//
// The dock reads /v1/me when it signs in or opens Settings, and twice after
// its own transcription ends (the language is stored once the recording is
// finalized: a first look may still see the one before).
class LastLanguage {
public:
	// What /v1/me said last time and was applied (kept in the settings).
	QString seen;

	// Our transcription ended: what was known before it, and no hand choice
	// since.
	void sessionEnded()
	{
		before = seen;
		handSince = false;
	}
	void setByHand() { handSince = true; }

	// /v1/me's lastLanguage (missing or null: nothing). `known`: whether the
	// code is one of the spoken languages offered here. `afterEnd`: a look
	// after our own transcription ended; `lastTry`: the last such look.
	// Returns the language to switch to, or an empty string.
	QString apply(const QJsonValue &value, const std::function<bool(const QString &)> &known, bool afterEnd,
		      bool lastTry)
	{
		if (!value.isString())
			return QString();
		const QString code = value.toString().trimmed().toLower();
		if (code.isEmpty() || !known(code))
			return QString();
		if (afterEnd) {
			// Chosen by hand since it ended: that holds.
			if (handSince)
				return QString();
			// A first look may still see the language from before; the last
			// look takes whatever it says.
			if (code == before && !lastTry)
				return QString();
		} else if (code == seen) {
			// Nothing finished since: a hand choice holds.
			return QString();
		}
		seen = code;
		return code;
	}

private:
	QString before;
	bool handSince = false;
};
