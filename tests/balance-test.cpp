// Balanced wrapping (src/balance.hpp), measured in characters. Run with tests/run.sh.
#include "../src/balance.hpp"

#include <cstdio>

static int failures = 0;
static void eq(const QStringList &got, const QStringList &want, const char *what)
{
	const bool ok = got == want;
	std::printf("%s %s: \"%s\"\n", ok ? "ok  " : "FAIL", what,
		    got.join(QStringLiteral(" | ")).toUtf8().constData());
	if (!ok) {
		std::printf("     want \"%s\"\n", want.join(QStringLiteral(" | ")).toUtf8().constData());
		failures++;
	}
}

int main()
{
	auto chars = [](const QString &s) {
		return int(s.size());
	};
	const QString title = QStringLiteral("Captions stopped at 2 hours, the longest live session on Pay as you go.");
	// Greedy at 60 leaves "go." alone; balanced splits it evenly.
	eq(balance_lines(title, 60, chars),
	   {QStringLiteral("Captions stopped at 2 hours, the"),
	    QStringLiteral("longest live session on Pay as you go.")},
	   "two even lines, not a lone word");
	eq(balance_lines(title, 200, chars), {title}, "fits: one line");
	eq(balance_lines(QStringLiteral("a b c d e f"), 3, chars),
	   {QStringLiteral("a b"), QStringLiteral("c d"), QStringLiteral("e f")}, "three lines stay three");
	eq(balance_lines(QStringLiteral("unbreakableword x"), 5, chars),
	   {QStringLiteral("unbreakableword"), QStringLiteral("x")}, "a word wider than the width");
	eq(balance_lines(QString(), 40, chars), {}, "empty");
	for (int w = 20; w <= 80; w++) {
		const QStringList b = balance_lines(title, w, chars);
		int widest = 0;
		for (const QString &l : b)
			widest = qMax(widest, int(l.size()));
		if (widest > w) {
			std::printf("FAIL width %d: a line of %d\n", w, widest);
			failures++;
		}
	}
	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
