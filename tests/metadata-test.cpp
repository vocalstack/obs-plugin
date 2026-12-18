#include "metadata.hpp"

#include <cstdio>

static int failures = 0;

static void check(bool ok, const char *what)
{
	if (!ok) {
		std::printf("FAIL: %s\n", what);
		failures++;
	}
}

static QString json(const QJsonObject &o)
{
	return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

int main()
{
	using metadata::Row;
	const QList<Row> rows{{"location", true, QJsonValue("Main hall")},
			      {"episode", true, QJsonValue(12)},
			      {"preacher", false, QJsonValue("John")},
			      {"topic", false, QJsonValue()}};

	// Kept per broadcast; none has a key of its own.
	QString store = metadata::withRows(QString(), "b1", rows);
	store = metadata::withRows(store, QString(), {{"event", true, QJsonValue("Sunday")}});
	check(metadata::rowsFor(store, "b1") == rows, "rows come back for their broadcast");
	check(metadata::rowsFor(store, QString()).size() == 1, "no broadcast has its own");
	check(metadata::rowsFor(store, "b2").isEmpty(), "another broadcast has none");
	store = metadata::withRows(store, "b1", {});
	check(metadata::rowsFor(store, "b1").isEmpty(), "emptied");

	// A new transcription: what is filled in, custom fields under custom.
	check(json(metadata::patchOf(rows)) ==
		      R"({"custom":{"preacher":"John"},"episode":12,"location":"Main hall"})",
	      "patch of rows");

	// While live: changes, and null for what went.
	QList<Row> after = rows;
	after[0].value = QJsonValue("Chapel");
	after.removeAt(2);
	after[2].value = QJsonValue("Grace"); // topic, filled in
	check(json(metadata::diff(rows, after)) ==
		      R"({"custom":{"preacher":null,"topic":"Grace"},"location":"Chapel"})",
	      "diff");
	check(metadata::diff(rows, rows).isEmpty(), "no change, no patch");
	QList<Row> emptied = rows;
	emptied[1].value = QJsonValue(QString());
	check(json(metadata::diff(rows, emptied)) == R"({"episode":null})", "emptied value clears");

	check(!metadata::offered("recordedAt") && !metadata::offered("externalId") && metadata::offered("event"),
	      "offered fields");
	check(metadata::text(QJsonValue(12)) == "12" && metadata::text(QJsonArray{"a", "b"}) == "a, b", "text");

	// The folded line: as many names as fit, and "+N" for the rest.
	{
		const auto more = [](int) { return 20; };
		const QList<int> w{50, 60, 40};
		check(metadata::fitting(w, 10, more, 500) == 3, "all fit");
		check(metadata::fitting(w, 10, more, 170) == 3, "all fit exactly, no +N");
		check(metadata::fitting(w, 10, more, 169) == 2, "two and +1");
		check(metadata::fitting(w, 10, more, 150) == 2, "two and +1 exactly");
		check(metadata::fitting(w, 10, more, 149) == 1, "one and +2");
		check(metadata::fitting(w, 10, more, 10) == 1, "one at least, elided");
		check(metadata::fitting({}, 10, more, 100) == 0, "none");
		check(metadata::fitting({300}, 10, more, 100) == 1, "a lone long one, elided");
	}

	// How each field is asked for.
	check(metadata::captureOf("preacher", "text", "type") == "type", "VocalStack's word wins");
	check(metadata::captureOf("externalUrl", "link", "pick") == "pick", "even on a system field");
	check(metadata::captureOf("externalUrl", "link", "") == "external", "a link another program writes");
	check(metadata::captureOf("recordedAt", "datetime", "") == "external", "the stream's own time");
	check(metadata::captureOf("description", "long_text", "") == "type", "typed each time");
	check(metadata::captureOf("notes", "long_text", "") == "type", "long text is typed");
	check(metadata::captureOf("preacher", "text", "") == "pick", "the rest picked");
	check(metadata::captureOf("preacher", "text", "sometimes") == "pick", "an unknown word: the default");

	std::printf("metadata: %d failures\n", failures);
	return failures ? 1 : 0;
}
