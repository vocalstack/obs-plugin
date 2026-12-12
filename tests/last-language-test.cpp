// The spoken language following /v1/me lastLanguage (src/last-language.hpp).
// Run with tests/run.sh.
#include "../src/last-language.hpp"

#include <QSet>
#include <cstdio>

static int failures = 0;
static void eq(const char *what, const QString &got, const char *want)
{
	const bool ok = got == QString::fromUtf8(want);
	std::printf("%s %s (got \"%s\")\n", ok ? "ok  " : "FAIL", what, got.toUtf8().constData());
	if (!ok)
		failures++;
}

int main()
{
	const QSet<QString> offered = {"de", "en", "it", "ca", "zh"};
	auto known = [&](const QString &c) { return offered.contains(c); };
	LastLanguage l;

	// Before the server has the field, or before a first finished one.
	eq("missing field: nothing", l.apply(QJsonValue(QJsonValue::Undefined), known, false, false), "");
	eq("null: nothing", l.apply(QJsonValue(QJsonValue::Null), known, false, false), "");
	eq("not a string: nothing", l.apply(QJsonValue(3), known, false, false), "");
	eq("empty: nothing", l.apply(QJsonValue(""), known, false, false), "");
	eq("a code not offered here: nothing", l.apply(QJsonValue("xx"), known, false, false), "");

	// Sign-in: a language finished before is taken.
	eq("sign-in: de", l.apply(QJsonValue("de"), known, false, false), "de");
	eq("seen kept", l.seen, "de");
	eq("case and spaces: same code, nothing new", l.apply(QJsonValue(" DE "), known, false, false), "");
	// The person picks Auto by hand: opening Settings again does not undo it.
	l.setByHand();
	eq("hand choice holds on the next look", l.apply(QJsonValue("de"), known, false, false), "");

	// A session on Auto ends; VocalStack detected Italian.
	l.sessionEnded();
	eq("first look still sees the old language: wait", l.apply(QJsonValue("de"), known, true, false), "");
	eq("second look: it", l.apply(QJsonValue("it"), known, true, true), "it");

	// A session ends in the same language as before: the last look sets it
	// (the person had set Auto by hand before it started).
	l.sessionEnded();
	eq("same language, first look: wait", l.apply(QJsonValue("it"), known, true, false), "");
	eq("same language, last look: it", l.apply(QJsonValue("it"), known, true, true), "it");

	// Chosen by hand right after the end: that holds over both looks.
	l.sessionEnded();
	l.setByHand();
	eq("hand choice after the end holds (first look)", l.apply(QJsonValue("ca"), known, true, false), "");
	eq("hand choice after the end holds (last look)", l.apply(QJsonValue("ca"), known, true, true), "");
	// …until another one finishes, or a later sign-in sees something new.
	eq("a later sign-in sees a newer one: ca", l.apply(QJsonValue("ca"), known, false, false), "ca");

	// The first look already has the new language.
	l.sessionEnded();
	eq("first look already new: zh", l.apply(QJsonValue("zh"), known, true, false), "zh");
	eq("second look, same: already set, set again harmlessly", l.apply(QJsonValue("zh"), known, true, true), "zh");

	// The server says null after the end (an older server): nothing changes.
	l.sessionEnded();
	eq("null after the end: nothing", l.apply(QJsonValue(QJsonValue::Null), known, true, true), "");

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
