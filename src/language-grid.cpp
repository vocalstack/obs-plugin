#include "language-grid.hpp"

#include <algorithm>

int LanguageGridFit::height() const
{
	return rows > 0 ? rows * rowHeight + (rows - 1) * gapY : 0;
}

int grid_row_height(int px)
{
	return px * 2 + 2;
}

int grid_row_gap(int px)
{
	// Small text, tight rows: the rows stay apart by their own padding.
	return px >= 12 ? 4 : 2;
}

int grid_max_column(int px)
{
	return px * 19;
}

int grid_min_column(int px)
{
	return 28 + px * 14;
}

static LanguageGridFit with_columns(int count, int columns, int px)
{
	LanguageGridFit f;
	f.columns = std::max(1, std::min(columns, count));
	f.rows = (count + f.columns - 1) / f.columns;
	f.fontPx = px;
	f.rowHeight = grid_row_height(px);
	f.gapY = grid_row_gap(px);
	return f;
}

LanguageGridFit fit_language_grid(int count, int width, int height, int basePx, int minPx,
				  const std::function<int(int)> &minColumn)
{
	count = std::max(1, count);
	minPx = std::min(minPx, basePx);
	for (int px = basePx; px >= minPx; px--) {
		const int rowH = grid_row_height(px), gap = grid_row_gap(px);
		const int maxRows = (height + gap) / (rowH + gap);
		if (maxRows < 1)
			continue;
		// As few columns as the height allows; more when they would be
		// wider than a name needs.
		int columns = (count + maxRows - 1) / maxRows;
		const int widest = grid_max_column(px) + GRID_GAP_X;
		columns = std::max(columns, (width + GRID_GAP_X + widest - 1) / widest);
		LanguageGridFit f = with_columns(count, columns, px);
		const int columnW = (width - (f.columns - 1) * GRID_GAP_X) / f.columns;
		if (columnW >= minColumn(px) && f.height() <= height)
			return f;
	}
	const int columns = std::max(1, (width + GRID_GAP_X) / (minColumn(minPx) + GRID_GAP_X));
	LanguageGridFit f = with_columns(count, columns, minPx);
	f.scrolls = f.height() > height;
	return f;
}

void grid_cell(const LanguageGridFit &fit, int index, int &column, int &row)
{
	const int rows = std::max(1, fit.rows);
	column = index / rows;
	row = index % rows;
}
