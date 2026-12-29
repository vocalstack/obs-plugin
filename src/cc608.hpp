#pragma once

#include <QString>

// What CEA-608 closed captions can carry. OBS's encoder (libcaption) sends
// only these 177 characters (printable ASCII, the special North American
// set, the extended Spanish/French/Portuguese/German/Danish sets) and drops
// every other one without a word. tests/cc608-test.cpp checks the table
// against libcaption itself.
bool cc608_encodable(char32_t c);

// The share of a caption's visible characters (spaces aside) CC would drop,
// 0 to 1; 0 for an empty one.
double cc608_dropped_share(const QString &text);

// Whether CC would drop most of a caption's letters (more than half): what
// is left of it, stray figures and punctuation, is not a caption, so it is
// not sent. A caption with no letters at all is readable.
bool cc608_unreadable(const QString &text);

// The caption as CC can carry it: a letter CC has none for becomes the
// nearest one it has (ń n, ł l, ộ ô, æ ae, … ...), and what has no near one
// is left out. OBS cuts a caption row at the first character it can't send,
// so the rest of the row would be lost: "Dzień dobry" reached viewers as
// "Dzie".
QString cc608_text(const QString &text);

// How well a language (a code such as "pl" or "pt-BR") comes through CC:
// fully; with some letters dropped; or not at all (a script CC has no
// letters for). A code not in the table may drop letters.
enum class CcSupport { Full, Partial, None };
CcSupport cc_support(const QString &code);

// Whether CC is dropping most of what it is sent: over the last few
// captions, more than half their characters. Cheap: counts as they come.
class CcDropWatch {
public:
	// A caption sent to CC; true when dropping() changed.
	bool add(const QString &text);
	bool dropping() const { return isDropping; }
	void reset();

private:
	static constexpr int WINDOW = 5, MIN_SEEN = 8;
	int seen[WINDOW] = {}, dropped[WINDOW] = {};
	int next = 0;
	bool isDropping = false;
};
