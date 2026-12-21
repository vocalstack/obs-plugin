// The language picker's search (src/language-search.hpp). Run with tests/run.sh.
#include "../src/language-search.hpp"

#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

static QStringList found(const QList<LanguageSearchItem> &items, const QString &query)
{
	QStringList codes;
	for (const int i : filter_languages(items, query))
		codes << items[i].code;
	return codes;
}

int main()
{
	const QList<LanguageSearchItem> items{
		{QStringLiteral("English"), QStringLiteral("en")},
		{QStringLiteral("Español"), QStringLiteral("es")},
		{QStringLiteral("French"), QStringLiteral("fr")},
		{QStringLiteral("Haitian Creole"), QStringLiteral("ht")},
		{QStringLiteral("Norwegian Bokmål"), QStringLiteral("nb")},
		{QStringLiteral("Polski"), QStringLiteral("pl")},
		{QStringLiteral("Portuguese"), QStringLiteral("pt")},
		{QStringLiteral("Portuguese (Brazil)"), QStringLiteral("pt-BR")},
		{QStringLiteral("Türkçe"), QStringLiteral("tr")},
		{QStringLiteral("Łacina"), QStringLiteral("la")},
	};

	check("nothing typed: every language", found(items, QString()).size() == items.size());
	check("spaces only: every language", found(items, QStringLiteral("   ")).size() == items.size());
	check("start of a name", found(items, QStringLiteral("fre")) == QStringList{"fr"});
	check("any case", found(items, QStringLiteral("FRE")) == QStringList{"fr"});
	check("accents off what is typed", found(items, QStringLiteral("espanol")) == QStringList{"es"});
	check("accents off the name", found(items, QStringLiteral("ESPAÑ")) == QStringList{"es"});
	check("accents inside a word", found(items, QStringLiteral("turkce")) == QStringList{"tr"});
	check("a letter with a stroke", found(items, QStringLiteral("lac")) == QStringList{"la"});
	check("a later word of the name", found(items, QStringLiteral("cre")) == QStringList{"ht"});
	check("a word in brackets", found(items, QStringLiteral("brazil")) == QStringList{"pt-BR"});
	check("two words, each starting one", found(items, QStringLiteral("port bra")) == QStringList{"pt-BR"});
	check("two words, one missing", found(items, QStringLiteral("port xyz")).isEmpty());
	check("the code", found(items, QStringLiteral("ht")) == QStringList{"ht"});
	check("the start of a code", found(items, QStringLiteral("pt")) == (QStringList{"pt", "pt-BR"}));
	check("a whole regional code", found(items, QStringLiteral("pt-br")) == QStringList{"pt-BR"});
	check("in the list's order", found(items, QStringLiteral("p")) == (QStringList{"pl", "pt", "pt-BR"}));
	check("not inside a word", found(items, QStringLiteral("glish")).isEmpty());
	check("nothing found", found(items, QStringLiteral("zz")).isEmpty());
	check("a diacritic-only name word", language_matches(QStringLiteral("Bokmål"), QStringLiteral("nb"), QStringLiteral("bokmal")));
	check("fold: accents and case", language_fold(QStringLiteral("ÉCOLE")) == QStringLiteral("ecole"));

	if (failures)
		std::printf("%d failed\n", failures);
	return failures ? 1 : 0;
}
