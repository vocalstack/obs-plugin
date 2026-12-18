#pragma once

#include <QList>
#include <QPair>
#include <QString>

// The languages heard in this transcription on Auto detect, from each
// committed line's language. The one shown is the latest line's.
class HeardLanguages {
public:
	void clear()
	{
		counts.clear();
		shownCode.clear();
	}

	// A line in `code`. Returns whether the one shown changed.
	bool add(const QString &code)
	{
		if (code.isEmpty())
			return false;
		bool found = false;
		for (auto &c : counts)
			if (c.first == code) {
				c.second++;
				found = true;
			}
		if (!found)
			counts.append({code, 1});
		const bool changed = shownCode != code;
		shownCode = code;
		return changed;
	}

	QString shown() const { return shownCode; }
	// The other languages heard, besides the one shown.
	int others() const { return counts.isEmpty() ? 0 : int(counts.size()) - 1; }
	// Every language heard and its lines, in the order first heard.
	const QList<QPair<QString, int>> &all() const { return counts; }

private:
	QList<QPair<QString, int>> counts;
	QString shownCode;
};
