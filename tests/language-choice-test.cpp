// The language picker's ticks and which language a click can take
// (src/language-choice.hpp). Run with tests/run.sh.
#include "../src/language-choice.hpp"

#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

int main()
{
	const QStringList none;
	check("tick: first one", toggle_chosen(none, "de") == QStringList{"de"});
	check("tick: a new one goes last", toggle_chosen({"de", "fr"}, "ja") == (QStringList{"de", "fr", "ja"}));
	check("untick: the rest keep their order", toggle_chosen({"de", "fr", "ja"}, "fr") == (QStringList{"de", "ja"}));
	check("tick then untick: as it was", toggle_chosen(toggle_chosen({"de"}, "fr"), "fr") == QStringList{"de"});
	check("untick: a code twice (older settings) goes altogether",
	      toggle_chosen({"de", "fr", "de"}, "de") == QStringList{"fr"});
	check("count: none", chosen_count(none) == 0);
	check("count: each once", chosen_count({"de", "fr", "de"}) == 2);

	// Disabled: Japanese (1) and Korean (3), of English, Japanese, German, Korean.
	const QList<bool> disabled{false, true, false, true};
	check("first pickable: the first found", first_pickable({0, 1, 2}, disabled) == 0);
	check("first pickable: a disabled first is passed over", first_pickable({1, 2}, disabled) == 1);
	check("first pickable: none can be picked", first_pickable({1, 3}, disabled) == -1);
	check("first pickable: nothing found", first_pickable({}, disabled) == -1);
	check("first pickable: out of range is passed over", first_pickable({7, 2}, disabled) == 1);

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
