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

	// Whether it is still being detected: what Auto detect's wait goes by.
	check("nothing heard: being detected", h.detecting());
	h.add("ru");
	check("the first line has a language: detected", !h.detecting());
	h.add("ru");
	check("more of the same: detected", !h.detecting());
	h.add("es");
	check("a line in another language: being detected", h.detecting() && h.shown() == "es");
	h.add("es");
	check("a second one agrees: detected", !h.detecting());
	h.add("ru");
	h.add("es");
	check("one line of another, then back: detected", !h.detecting() && h.shown() == "es");
	h.add("de");
	h.add("fr");
	check("a third language after it: being detected", h.detecting());
	h.settle();
	check("nothing went back on it: detected", !h.detecting() && h.shown() == "fr");
	h.add("");
	check("a line with no language changes nothing", !h.detecting() && h.shown() == "fr");
	h.clear();
	check("cleared: being detected again", h.detecting());
	h.settle();
	check("nothing heard settles nothing", h.detecting());
	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
