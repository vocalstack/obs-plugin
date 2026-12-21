#pragma once

#include <functional>

// How the language picker lays out its languages so all of them show at once:
// columns of rows, read down then across, as many columns as the height
// calls for, the text as large as fits. Pure (tests/language-grid-test.cpp).
struct LanguageGridFit {
	int columns = 1, rows = 0;
	int rowHeight = 0, gapY = 0, fontPx = 0;
	// Too small a space even at the smallest text: the grid scrolls.
	bool scrolls = false;
	// The grid's height for its rows (what it needs, not the space given).
	int height() const;
};

// The gap between columns, in px.
constexpr int GRID_GAP_X = 8;
// A row's height and the gap under it for text of `px`; the widest a
// column is let be; and, without measuring, the narrowest one a long name
// with its tag fits.
int grid_row_height(int px);
int grid_row_gap(int px);
int grid_max_column(int px);
int grid_min_column(int px);

// `count` languages in `width` × `height` px, the text from `basePx` (the
// page's size) down to `minPx`; a column at text `px` no narrower than
// `minColumn(px)` (the widest name and tag, measured).
LanguageGridFit fit_language_grid(int count, int width, int height, int basePx, int minPx = 10,
				  const std::function<int(int)> &minColumn = grid_min_column);

// Where the item at `index` sits (down the columns): its column and row.
void grid_cell(const LanguageGridFit &fit, int index, int &column, int &row);
