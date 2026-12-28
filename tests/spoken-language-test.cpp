// The language the dock starts on and what the choice of it shows beside it
// (src/spoken-language.hpp). Run with tests/run.sh.
#include "../src/spoken-language.hpp"

#include <cstdio>

static int failures = 0;
static void eq(const char *what, const QString &got, const QString &want)
{
	const bool ok = got == want;
	std::printf("%s %s (got \"%s\")\n", ok ? "ok  " : "FAIL", what, got.toUtf8().constData());
	if (!ok)
		failures++;
}

int main()
{
	const QStringList offered{"en", "de", "it", "pt", "zh", "no", "nn", "jw", "he", "tl"};

	// One language stands for the last one used, else OBS's own, else English.
	eq("the last one used comes first", one_language("it", "de-DE", offered), "it");
	eq("then the one OBS is shown in", one_language("", "de-DE", offered), "de");
	eq("whichever country it is from", one_language("", "pt-BR", offered), "pt");
	eq("or script", one_language("", "zh-TW", offered), "zh");
	eq("Norwegian by its other code", one_language("", "nb-NO", offered), "no");
	eq("the other Norwegian", one_language("", "nn-NO", offered), "nn");
	eq("Filipino", one_language("", "fil-PH", offered), "tl");
	eq("one that can't be transcribed: English", one_language("", "gd-GB", offered), "en");
	eq("nothing to go by: English", one_language("", "", offered), "en");
	eq("a last one no longer transcribed is passed over", one_language("xx", "de-DE", offered), "de");

	// Before the list has come (the first seconds of a new install).
	eq("no list yet: OBS's language all the same", one_language("", "ro-RO", {}), "ro");
	eq("no list yet: the last one used", one_language("it", "ro-RO", {}), "it");
	eq("no list yet, one that can't be transcribed: English", one_language("", "gd-GB", {}), "en");
	eq("no list yet, OBS in English", one_language("", "en-US", {}), "en");

	// Never Auto detect, whatever there is to go by.
	bool named = true;
	for (const QString &last : {"", "de", "xx"})
		for (const QString &locale : {"", "en-US", "de-DE", "gd-GB", "xx"})
			for (const QStringList &list : {QStringList(), offered, QStringList{"de"}})
				named = named && !one_language(last, locale, list).isEmpty();
	eq("it always names a language", named ? "yes" : "no", "yes");

	// The flags beside Auto detect: one's own first, three of them, no two alike.
	const QHash<QString, QString> flags{{"en", "🇬🇧"}, {"es", "🇪🇸"}, {"ja", "🇯🇵"}, {"fr", "🇫🇷"}, {"de", "🇩🇪"}, {"ca", "🇪🇸"}};
	eq("the person's own language is the first flag", spoken_flags("de", flags).join(""), "🇩🇪🇪🇸🇯🇵");
	eq("one of the usual three is not there twice", spoken_flags("es", flags).join(""), "🇪🇸🇯🇵🇬🇧");
	eq("nor two languages with one flag", spoken_flags("ca", flags).join(""), "🇪🇸🇯🇵🇬🇧");
	eq("a language without a flag", spoken_flags("xx", flags).join(""), "🇪🇸🇯🇵🇬🇧");
	eq("before the list has come", spoken_flags("de", {}).join(""), "🇪🇸🇯🇵🇬🇧");

	// The picture of a flag, by its country.
	eq("a country's flag", flag_country("🇬🇧"), "gb");
	eq("Wales's", flag_country("🏴\U000E0067\U000E0062\U000E0077\U000E006C\U000E0073\U000E007F"), "gb-wls");
	eq("a globe is no country", flag_country("🌐"), "");
	eq("nor is nothing", flag_country(""), "");

	std::printf("%s\n", failures ? "FAILED" : "all passed");
	return failures ? 1 : 0;
}
