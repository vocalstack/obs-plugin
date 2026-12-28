#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

// What the choice of the spoken language (One language or Auto detect,
// spoken-choice.hpp) shows beside what is set: the language One language
// stands for before one was ever picked, and the flags on Auto detect's side.
// Pure: no widgets, no OBS (tests/spoken-language-test.cpp).

// What VocalStack transcribes, for as long as its own list (/v1/languages) has
// not come: a new install starts on the right language with no answer yet.
inline const QStringList &spoken_languages_known()
{
	static const QStringList codes = QStringLiteral(
		"af am ar as az ba be bg bn bo br bs ca cs cy da de el en es et eu fa fi fo fr gl gu ha haw he hi hr ht "
		"hu hy id is it ja jw ka kk km kn ko la lb ln lo lt lv mg mi mk ml mn mr ms mt my ne nl nn no oc pa pl "
		"ps pt ro ru sa sd si sk sl sn so sq sr su sv sw ta te tg th tk tl tr tt uk ur uz vi yi yo yue zh")
						 .split(QLatin1Char(' '));
	return codes;
}

// The code VocalStack has for the language OBS is shown in ("de-DE": "de");
// `offered`, the languages it transcribes (empty: not known yet). Empty: none
// of them.
inline QString language_of_locale(const QString &obsLocale, const QStringList &offered)
{
	const QStringList &can = offered.isEmpty() ? spoken_languages_known() : offered;
	const QString lang = obsLocale.section(QLatin1Char('-'), 0, 0).toLower();
	// Where the two name a language differently.
	static const QHash<QString, QString> also{{"nb", "no"}, {"fil", "tl"}, {"jv", "jw"}};
	for (const QString &code : {obsLocale.toLower(), lang, also.value(lang)})
		if (!code.isEmpty() && can.contains(code))
			return code;
	return QString();
}

// The language One language stands for, and the one a new install starts on:
// the one last used, else the one OBS is shown in, else English. Never Auto
// detect: that is only ever picked.
inline QString one_language(const QString &last, const QString &obsLocale, const QStringList &offered)
{
	if (!last.isEmpty() && (offered.isEmpty() || offered.contains(last)))
		return last;
	const QString own = language_of_locale(obsLocale, offered);
	if (!own.isEmpty())
		return own;
	return offered.isEmpty() || offered.contains(QStringLiteral("en")) ? QStringLiteral("en") : offered.first();
}

// Three flags for "any of these": the person's own language's first, then
// others, none twice. `flags`: by language code, from /v1/languages; empty
// (not loaded yet), the others' own.
inline QStringList spoken_flags(const QString &own, const QHash<QString, QString> &flags)
{
	static const QList<QPair<QString, QString>> others{
		{"es", QStringLiteral("🇪🇸")}, {"ja", QStringLiteral("🇯🇵")}, {"en", QStringLiteral("🇬🇧")}, {"fr", QStringLiteral("🇫🇷")}};
	QStringList out;
	auto add = [&out](const QString &flag) {
		if (!flag.isEmpty() && !out.contains(flag) && out.size() < 3)
			out << flag;
	};
	add(flags.value(own));
	for (const auto &[code, flag] : others)
		add(flags.isEmpty() ? flag : flags.value(code));
	return out;
}

// The country a flag emoji stands for, in lower case: "gb" for 🇬🇧,
// "gb-wls" for Wales's; empty for anything else (a globe).
inline QString flag_country(const QString &emoji)
{
	const QList<uint> points = emoji.toUcs4();
	QString out;
	if (points.size() == 2) {
		for (uint c : points) {
			if (c < 0x1F1E6 || c > 0x1F1FF)
				return QString();
			out += QChar(ushort('a' + (c - 0x1F1E6)));
		}
		return out;
	}
	// A black flag, then the region's letters as tags, then the end tag.
	if (points.size() < 5 || points.first() != 0x1F3F4 || points.last() != 0xE007F)
		return QString();
	for (int i = 1; i < points.size() - 1; i++) {
		if (points[i] < 0xE0030 || points[i] > 0xE007A)
			return QString();
		out += QChar(ushort(points[i] - 0xE0000));
	}
	return out.left(2) + QLatin1Char('-') + out.mid(2);
}
