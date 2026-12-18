// The languages heard on Auto detect (src/heard-languages.hpp).
// Run with tests/run.sh.
#include "../src/heard-languages.hpp"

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
	HeardLanguages h;
	check("nothing heard: none shown", h.shown().isEmpty() && h.others() == 0);
	check("an empty code is ignored", !h.add("") && h.shown().isEmpty());
	check("the first is shown at once", h.add("fr") && h.shown() == "fr");
	check("the same again: no change", !h.add("fr") && h.others() == 0);
	check("another language: the latest is shown", h.add("es") && h.shown() == "es");
	check("and the first still counts as heard", h.others() == 1);
	check("back to the first", h.add("fr") && h.shown() == "fr");
	check("a third language", h.add("de") && h.others() == 2);
	check("counts in the order first heard", h.all().size() == 3 && h.all()[0].first == "fr" &&
							  h.all()[0].second == 3 && h.all()[1].second == 1);
	h.clear();
	check("cleared: none shown", h.shown().isEmpty() && h.all().isEmpty());
	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
