#pragma once

#include <QCoreApplication>
#include <QString>

// A number with the thing it counts ("1 hour", "5 hours"), in the form the
// interface's language has for that number: Russian has three ("1 час",
// "2 часа", "5 часов"), Arabic six, Japanese one.
//
// `many` is the text the translations are looked up by (data/translations),
// with %n where the number goes (%Ln: with the language's thousands
// separator). English is as written here, `one` for 1 and `many` for every
// other number, so it is right with no translation loaded (the unit tests
// load none). Where English says the same for 1, tr("%n listening", nullptr,
// n) does as well.
inline QString counted(const char *one, const char *many, int n)
{
	const QString text = QCoreApplication::translate("Counted", many, nullptr, n);
	if (n != 1)
		return text;
	// Untranslated, `many` comes back as written with its number filled in.
	QString asWritten = QString::fromUtf8(many);
	asWritten.replace(QLatin1String("%Ln"), QLatin1String("1")).replace(QLatin1String("%n"), QLatin1String("1"));
	return text == asWritten ? QString::fromUtf8(one) : text;
}
