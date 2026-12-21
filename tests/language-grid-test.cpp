// The language picker's grid (src/language-grid.cpp): every language at once, as
// large as fits. Run with tests/run.sh.
#include "../src/language-grid.hpp"

#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

// A long name with its tag, measured as the picker's font has it: about 14 px per px of text.
static int measured(int px)
{
	return px * 14;
}

static bool fits(const LanguageGridFit &f, int count, int width, int height, int (*minColumn)(int) = measured)
{
	const int columnW = (width - (f.columns - 1) * GRID_GAP_X) / f.columns;
	return !f.scrolls && f.columns * f.rows >= count && f.height() <= height && columnW >= minColumn(f.fontPx);
}

int main()
{
	// 100 languages in the space a 1440 × 900 OBS window gives the grid.
	LanguageGridFit f = fit_language_grid(100, 1200, 560, 13, 10, measured);
	check("1440 × 900: all at the page's size", fits(f, 100, 1200, 560) && f.fontPx == 13);
	check("1440 × 900: 5 to 7 columns", f.columns >= 5 && f.columns <= 7);

	// 1920 × 1080: roomier; columns no wider than a name needs.
	f = fit_language_grid(100, 1600, 740, 13, 10, measured);
	check("1920 × 1080: all at the page's size", fits(f, 100, 1600, 740) && f.fontPx == 13);
	check("1920 × 1080: columns not too wide",
	      (1600 - (f.columns - 1) * GRID_GAP_X) / f.columns <= grid_max_column(13) + GRID_GAP_X);

	// 1280 × 720: smaller text, tighter rows, still no scrolling.
	f = fit_language_grid(100, 1200, 380, 13, 10, measured);
	check("1280 × 720: all, smaller text", fits(f, 100, 1200, 380) && f.fontPx < 13);
	check("1280 × 720: tighter rows", f.gapY < grid_row_gap(13));

	// The measured width decides: a wider name needs fewer columns.
	const LanguageGridFit narrow = fit_language_grid(100, 1200, 560, 13, 10, [](int px) { return px * 12; });
	const LanguageGridFit wide = fit_language_grid(100, 1200, 560, 13, 10, [](int px) { return px * 22; });
	check("a wider minimum: smaller text or fewer columns",
	      wide.fontPx < narrow.fontPx || wide.columns < narrow.columns || wide.scrolls);

	// Every item has its own cell, down the columns.
	int col = 0, row = 0;
	grid_cell(f, 0, col, row);
	check("first item: top left", col == 0 && row == 0);
	grid_cell(f, f.rows, col, row);
	check("down then across", col == 1 && row == 0);

	// Too small for any size: the smallest text, as many columns as fit, scrolling.
	f = fit_language_grid(100, 400, 200, 13);
	check("tiny: scrolls at the smallest size", f.scrolls && f.fontPx == 10 && f.columns >= 1);
	check("tiny: columns still fit the width", (400 - (f.columns - 1) * GRID_GAP_X) / f.columns >= grid_min_column(10));
	check("unmeasured: a long name and its tag fit", grid_min_column(12) >= 12 * 14);

	// A few languages: no more columns than items.
	f = fit_language_grid(3, 1200, 560, 13);
	check("3 items: at most 3 columns, one row", f.columns <= 3 && f.rows >= 1 && !f.scrolls);

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
