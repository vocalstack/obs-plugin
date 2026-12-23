#include "cc608.hpp"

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
