#pragma once

#include <QString>
#include <QStringList>

// Balanced wrapping, as CSS's text-wrap: balance: the same number of lines
// the text needs at `width`, made as even as they can be, so no line is
// left with one or two words. `measure` gives a string's width in the same
// units as `width` (a font's horizontalAdvance). Words longer than `width`
// stay on lines of their own.
template<typename Measure> QStringList balance_lines(const QString &text, int width, Measure measure)
{
	const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
	auto wrap = [&](int w) {
		QStringList lines;
		QString line;
		for (const QString &word : words) {
			const QString longer = line.isEmpty() ? word : line + QLatin1Char(' ') + word;
			if (!line.isEmpty() && measure(longer) > w) {
				lines << line;
				line = word;
			} else {
				line = longer;
			}
		}
		if (!line.isEmpty())
			lines << line;
		return lines;
	};
	const QStringList greedy = wrap(width);
	if (greedy.size() <= 1 || width <= 0)
		return greedy;
	// The narrowest width that still needs no more lines.
	int lo = 0, hi = width;
	for (const QString &word : words)
		lo = qMax(lo, qMin(measure(word), width));
	while (lo < hi) {
		const int mid = (lo + hi) / 2;
		if (wrap(mid).size() <= greedy.size())
			hi = mid;
		else
			lo = mid + 1;
	}
	return wrap(lo);
}
