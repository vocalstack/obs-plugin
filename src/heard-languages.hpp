#pragma once

#include <QList>
#include <QPair>
#include <QString>

// The languages heard in this transcription on Auto detect, from each
// committed line's language. The one shown is the latest line's. Until a
// first line has a language, and from a line in another one until a second
// agrees (or nothing more comes: settle()), it is still being detected:
// VocalStack may yet go back on it.
class HeardLanguages {
public:
	void clear()
	{
		counts.clear();
		shownCode.clear();
		settledCode.clear();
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
		if (settledCode.isEmpty() || !changed)
			settledCode = code;
		shownCode = code;
		return changed;
	}

	// Whether the language is still being detected.
	bool detecting() const { return shownCode.isEmpty() || shownCode != settledCode; }
	// No line went back on the one shown for a while: it is that one.
	void settle() { settledCode = shownCode; }

	QString shown() const { return shownCode; }
	// The other languages heard, besides the one shown.
	int others() const { return counts.isEmpty() ? 0 : int(counts.size()) - 1; }
	// Every language heard and its lines, in the order first heard.
	const QList<QPair<QString, int>> &all() const { return counts; }

private:
	QList<QPair<QString, int>> counts;
	QString shownCode, settledCode;
};
