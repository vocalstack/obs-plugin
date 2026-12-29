#include "cc608.hpp"

#include <QList>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <iterator>

// libcaption's eia608_char_map, as code points (beyond printable ASCII).
static const char32_t EXTENDED[] = {
	0x00A0, 0x00A1, 0x00A2, 0x00A3, 0x00A4, 0x00A5, 0x00A6, 0x00A9, 0x00AB, 0x00AE, 0x00B0, 0x00BB, 0x00BD,
	0x00BF, 0x00C0, 0x00C1, 0x00C2, 0x00C3, 0x00C4, 0x00C5, 0x00C7, 0x00C8, 0x00C9, 0x00CA, 0x00CB, 0x00CC,
	0x00CD, 0x00CE, 0x00CF, 0x00D1, 0x00D2, 0x00D3, 0x00D4, 0x00D5, 0x00D6, 0x00D8, 0x00D9, 0x00DA, 0x00DB,
	0x00DC, 0x00DF, 0x00E0, 0x00E1, 0x00E2, 0x00E3, 0x00E4, 0x00E5, 0x00E7, 0x00E8, 0x00E9, 0x00EA, 0x00EB,
	0x00EC, 0x00ED, 0x00EE, 0x00EF, 0x00F1, 0x00F2, 0x00F3, 0x00F4, 0x00F5, 0x00F6, 0x00F7, 0x00F8, 0x00F9,
	0x00FA, 0x00FB, 0x00FC, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2120, 0x2122, 0x250C, 0x2510,
	0x2514, 0x2518, 0x2588, 0x266A};

bool cc608_encodable(char32_t c)
{
	if (c >= 0x20 && c <= 0x7E)
		return true;
	return std::binary_search(std::begin(EXTENDED), std::end(EXTENDED), c);
}

double cc608_dropped_share(const QString &text)
{
	int seen = 0, dropped = 0;
	for (char32_t c : text.toUcs4()) {
		if (QChar::isSpace(c))
			continue;
		seen++;
		if (!cc608_encodable(c))
			dropped++;
	}
	return seen ? double(dropped) / seen : 0.0;
}

bool cc608_unreadable(const QString &text)
{
	// By its letters: figures and punctuation come through in any script,
	// and alone they are what must not be sent ("3:2, 45, 2024").
	int letters = 0, dropped = 0;
	for (char32_t c : text.toUcs4()) {
		if (!QChar::isLetter(c))
			continue;
		letters++;
		if (!cc608_encodable(c))
			dropped++;
	}
	return dropped * 2 > letters;
}

// Characters whose nearest form Unicode's decomposition does not give.
static QString nearest(char32_t c)
{
	switch (c) {
	case 0x0141: return QStringLiteral("L");  // Ł
	case 0x0142: return QStringLiteral("l");  // ł
	case 0x0110: case 0x00D0: return QStringLiteral("D"); // Đ Ð
	case 0x0111: case 0x00F0: return QStringLiteral("d"); // đ ð
	case 0x00DE: return QStringLiteral("Th"); // Þ
	case 0x00FE: return QStringLiteral("th"); // þ
	case 0x00C6: return QStringLiteral("AE"); // Æ
	case 0x00E6: return QStringLiteral("ae"); // æ
	case 0x0152: return QStringLiteral("OE"); // Œ
	case 0x0153: return QStringLiteral("oe"); // œ
	case 0x0131: return QStringLiteral("i");  // ı
	case 0x018F: return QStringLiteral("E");  // Ə
	case 0x0259: return QStringLiteral("e");  // ə
	case 0x0126: return QStringLiteral("H");  // Ħ
	case 0x0127: return QStringLiteral("h");  // ħ
	case 0x014A: return QStringLiteral("Ng"); // Ŋ
	case 0x014B: return QStringLiteral("ng"); // ŋ
	case 0x00D7: return QStringLiteral("x");  // ×
	case 0x0138: return QStringLiteral("k");  // ĸ
	case 0x0166: return QStringLiteral("T");  // Ŧ
	case 0x0167: return QStringLiteral("t");  // ŧ
	case 0x1E9E: return QStringLiteral("SS"); // ẞ
	case 0x00B7: case 0x2219: case 0x22C5: return QStringLiteral("."); // the dot of col·lecció
	case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2212: return QStringLiteral("-");
	case 0x2015: return QString(QChar(0x2014));
	case 0x201A: case 0x2039: case 0x203A: case 0x2032: return QStringLiteral("'");
	case 0x201E: case 0x201F: case 0x2033: return QStringLiteral("\"");
	case 0x02BC: return QString(QChar(0x2019));
	case 0x20AC: return QStringLiteral("EUR"); // €
	default: return QString();
	}
}

QString cc608_text(const QString &text)
{
	QString out;
	const auto add = [&out](char32_t c) { out += QString::fromUcs4(&c, 1); };
	for (char32_t c : text.normalized(QString::NormalizationForm_C).toUcs4()) {
		if (cc608_encodable(c)) {
			add(c);
			continue;
		}
		if (QChar::isSpace(c)) {
			out += QLatin1Char(' ');
			continue;
		}
		const QString near = nearest(c);
		if (!near.isEmpty()) {
			out += near;
			continue;
		}
		// The letter under its marks, with the one mark CC has it with
		// (ộ is ô, ế is ê, ş is s).
		const QList<uint> parts = QString::fromUcs4(&c, 1).normalized(QString::NormalizationForm_KD).toUcs4();
		QString plain;
		bool all = !parts.isEmpty();
		for (int i = 0; i < parts.size() && all; i++) {
			const char32_t p = parts[i];
			if (QChar::isMark(p))
				continue;
			char32_t best = p;
			for (int j = i + 1; j < parts.size() && QChar::isMark(parts[j]); j++) {
				const char32_t pair[2] = {p, parts[j]};
				const QList<uint> one =
					QString::fromUcs4(pair, 2).normalized(QString::NormalizationForm_C).toUcs4();
				if (one.size() == 1 && cc608_encodable(one[0])) {
					best = one[0];
					break;
				}
			}
			if (cc608_encodable(best))
				plain += QString::fromUcs4(&best, 1);
			else if (!nearest(best).isEmpty())
				plain += nearest(best);
			else
				all = false;
		}
		if (all)
			out += plain;
	}
	return out;
}

CcSupport cc_support(const QString &code)
{
	// Every letter of the alphabet in CC's sets (rare ones aside: French œ ÿ).
	static const QSet<QString> full = {"en", "es", "fr", "de", "it", "pt", "nl", "sv", "fi", "gl", "ga", "af",
					   "id", "ms", "sw", "tl", "fil", "eu", "so", "zu", "xh", "jv", "su",
					   "sq", "la", "lb", "br", "ht", "mg", "sn"};
	// Scripts CC has no letters for.
	static const QSet<QString> none = {
		"ja", "zh", "ko", "yue", "wuu",                                     // CJK
		"ru", "uk", "be", "bg", "sr", "mk", "kk", "ky", "mn", "tg", "tt", "ba", "cv", // Cyrillic
		"ar", "fa", "ur", "ps", "sd", "ug", "ckb",                          // Arabic
		"he", "yi",                                                        // Hebrew
		"hi", "mr", "ne", "sa", "bn", "as", "pa", "gu", "or", "ta", "te", "kn", "ml", "si", // Indic
		"th", "lo", "km", "my", "bo", "dz",                                // Southeast Asian, Tibetan
		"ka", "hy", "am", "ti", "el", "dv", "iu", "chr"};
	const QString primary = code.section('-', 0, 0).section('_', 0, 0).trimmed().toLower();
	if (full.contains(primary))
		return CcSupport::Full;
	if (none.contains(primary))
		return CcSupport::None;
	// Polish, Czech, Slovak, Turkish, Romanian, Hungarian, Vietnamese,
	// Icelandic, the Baltic languages, Danish and Norwegian (æ), Catalan (·),
	// Welsh…, and any code not known here.
	return CcSupport::Partial;
}

bool CcDropWatch::add(const QString &text)
{
	int s = 0, d = 0;
	for (char32_t c : text.toUcs4()) {
		if (QChar::isSpace(c))
			continue;
		s++;
		if (!cc608_encodable(c))
			d++;
	}
	if (!s)
		return false;
	seen[next] = s;
	dropped[next] = d;
	next = (next + 1) % WINDOW;
	int totalSeen = 0, totalDropped = 0;
	for (int i = 0; i < WINDOW; i++) {
		totalSeen += seen[i];
		totalDropped += dropped[i];
	}
	const bool now = totalSeen >= MIN_SEEN && totalDropped * 2 > totalSeen;
	if (now == isDropping)
		return false;
	isDropping = now;
	return true;
}

void CcDropWatch::reset()
{
	*this = CcDropWatch();
}
