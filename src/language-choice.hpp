#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// What the language picker keeps as it is clicked: the languages ticked
// (several at once) and which of those found a click can take. Pure: no
// widgets, no OBS (tests/language-choice-test.cpp).

// `code` ticked, or (ticked already) unticked: the rest stay in the order
// they were ticked, a new one goes last.
inline QStringList toggle_chosen(const QStringList &chosen, const QString &code)
{
	QStringList out = chosen;
	if (!out.removeAll(code))
		out << code;
	return out;
}

// "3 chosen": how many are ticked (each once).
inline int chosen_count(const QStringList &chosen)
{
	QStringList seen;
	for (const QString &code : chosen)
		if (!seen.contains(code))
			seen << code;
	return int(seen.size());
}

// What Enter in the search takes: the first of those found (`shown`, as
// indexes into the list) that can be picked; -1 when none can.
inline int first_pickable(const QList<int> &shown, const QList<bool> &disabled)
{
	for (int k = 0; k < shown.size(); k++) {
		const int i = shown[k];
		if (i >= 0 && i < disabled.size() && !disabled[i])
			return k;
	}
	return -1;
}
