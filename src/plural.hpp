#pragma once

#include <QString>

#include <initializer_list>

// Which plural form a language has for a whole number of things: English has
// two ("1 hour", "5 hours"), Russian three ("1 час", "2 часа", "5 часов"),
// Arabic six, Japanese one. The rules are Unicode CLDR's, for whole numbers,
// under CLDR's names for the forms (a translation file gives one text per
// form its language has: data/translations, src/translator.cpp). Pure: no
// widgets, no OBS (tests/plural-test.cpp).
namespace plural {

enum Form { Zero, One, Two, Few, Many, Other, FormCount };

inline const char *name(Form form)
{
	static const char *const names[FormCount] = {"zero", "one", "two", "few", "many", "other"};
	return names[form];
}

// `locale`: as OBS names it ("ru-RU", "pt-BR"), or a bare language ("ru").
inline Form form(const QString &locale, int count)
{
	const QString language = locale.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0).toLower();
	auto is = [&language](std::initializer_list<const char *> codes) {
		for (const char *code : codes)
			if (language == QLatin1String(code))
				return true;
		return false;
	};
	const qint64 n = count < 0 ? -qint64(count) : count;
	const int n10 = int(n % 10), n100 = int(n % 100);

	// One form for every number.
	if (is({"id", "ja", "ko", "ms", "th", "vi", "zh"}))
		return Other;
	// 1 час, 2 часа, 5 часов; 21 час, 22 часа, 25 часов.
	if (is({"ru", "uk", "be"})) {
		if (n10 == 1 && n100 != 11)
			return One;
		return n10 >= 2 && n10 <= 4 && !(n100 >= 12 && n100 <= 14) ? Few : Many;
	}
	// 1 godzina, 2 godziny, 5 godzin; 21 godzin, 22 godziny.
	if (is({"pl"})) {
		if (n == 1)
			return One;
		return n10 >= 2 && n10 <= 4 && !(n100 >= 12 && n100 <= 14) ? Few : Many;
	}
	if (is({"cs", "sk"}))
		return n == 1 ? One : n >= 2 && n <= 4 ? Few : Other;
	if (is({"bs", "hr", "sr"})) {
		if (n10 == 1 && n100 != 11)
			return One;
		return n10 >= 2 && n10 <= 4 && !(n100 >= 12 && n100 <= 14) ? Few : Other;
	}
	if (is({"sl"}))
		return n100 == 1 ? One : n100 == 2 ? Two : n100 == 3 || n100 == 4 ? Few : Other;
	if (is({"lt"})) {
		const bool teens = n100 >= 11 && n100 <= 19;
		if (n10 == 1 && !teens)
			return One;
		return n10 >= 2 && !teens ? Few : Other;
	}
	if (is({"lv"})) {
		if (n10 == 0 || (n100 >= 11 && n100 <= 19))
			return Zero;
		return n10 == 1 ? One : Other;
	}
	if (is({"ro"})) {
		if (n == 1)
			return One;
		return n == 0 || (n100 >= 1 && n100 <= 19) ? Few : Other;
	}
	if (is({"ar"})) {
		if (n <= 2)
			return n == 0 ? Zero : n == 1 ? One : Two;
		return n100 >= 3 && n100 <= 10 ? Few : n100 >= 11 ? Many : Other;
	}
	if (is({"he"}))
		return n == 1 ? One : n == 2 ? Two : Other;
	if (is({"cy"}))
		return n == 0 ? Zero : n == 1 ? One : n == 2 ? Two : n == 3 ? Few : n == 6 ? Many : Other;
	// 1, 21, 31 take the form for one.
	if (is({"mk", "is"}))
		return n10 == 1 && n100 != 11 ? One : Other;
	if (is({"tl", "fil"}))
		return (n >= 1 && n <= 3) || (n10 != 4 && n10 != 6 && n10 != 9) ? One : Other;
	// 0 and 1 take the form for one. Portugal's Portuguese: only 1 does.
	if (is({"fr", "hy", "hi", "bn", "fa", "kn", "si"}) || (language == QLatin1String("pt") && !locale.endsWith(QLatin1String("PT"))))
		return n <= 1 ? One : Other;
	return n == 1 ? One : Other;
}

}
