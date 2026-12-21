#pragma once

#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

// The language picker's search: which languages what is typed finds. Pure:
// no widgets, no OBS (tests/language-search-test.cpp).

// Lower case, accents off, so "espanol" finds "Español" and "ESP" too.
inline QString language_fold(const QString &s)
{
	const QString d = s.normalized(QString::NormalizationForm_KD);
	QString out;
	out.reserve(d.size());
	for (const QChar ch : d) {
		if (ch.category() == QChar::Mark_NonSpacing || ch.category() == QChar::Mark_Enclosing ||
		    ch.category() == QChar::Mark_SpacingCombining)
			continue;
		// Letters with a stroke don't come apart: by hand.
		switch (ch.unicode()) {
		case 0x0141: // Ł
		case 0x0142: // ł
			out += QLatin1Char('l');
			continue;
		case 0x00D8: // Ø
		case 0x00F8: // ø
			out += QLatin1Char('o');
			continue;
		case 0x0110: // Đ
		case 0x0111: // đ
			out += QLatin1Char('d');
			continue;
		case 0x0131: // ı
			out += QLatin1Char('i');
			continue;
		case 0x00DF: // ß
			out += QStringLiteral("ss");
			continue;
		default:
			out += ch;
		}
	}
	return out.toCaseFolded();
}

// The words of a name: "Portuguese (Brazil)" is portuguese, brazil.
inline QStringList language_words(const QString &folded)
{
	static const QRegularExpression split(QStringLiteral("[\\s()\\[\\],/;:-]+"));
	return folded.split(split, Qt::SkipEmptyParts);
}

// Found by `query`: nothing typed finds every language; else its code
// starts with it ("pt" finds pt-BR), the name does, or each word typed
// starts a word of the name ("cre" finds Haitian Creole, "port bra"
// Portuguese (Brazil)).
inline bool language_matches(const QString &name, const QString &code, const QString &query)
{
	const QString q = language_fold(query.trimmed());
	if (q.isEmpty())
		return true;
	if (language_fold(code).startsWith(q))
		return true;
	const QString n = language_fold(name);
	if (n.startsWith(q))
		return true;
	const QStringList words = language_words(n);
	const QStringList typed = language_words(q);
	if (typed.isEmpty())
		return false;
	for (const QString &t : typed) {
		bool found = false;
		for (const QString &w : words)
			if (w.startsWith(t)) {
				found = true;
				break;
			}
		if (!found)
			return false;
	}
	return true;
}

struct LanguageSearchItem {
	QString name, code;
};

// The indexes of those `query` finds, in their order.
inline QList<int> filter_languages(const QList<LanguageSearchItem> &items, const QString &query)
{
	QList<int> found;
	for (int i = 0; i < items.size(); i++)
		if (language_matches(items[i].name, items[i].code, query))
			found << i;
	return found;
}
