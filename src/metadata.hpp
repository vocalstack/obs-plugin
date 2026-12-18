#pragma once

// A stream's metadata, as the dock keeps it for each broadcast and sends it
// to VocalStack (MetadataPatch: the eight system fields by key, the
// workspace's own under "custom"). QtCore only, for the tests.

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

namespace metadata {

struct Row {
	QString key;
	bool system = false;
	QJsonValue value; // string, number, bool or a list of strings; null: not filled in yet
	bool operator==(const Row &o) const { return key == o.key && system == o.system && value == o.value; }
};

// Not offered: a live stream's own time is when it was recorded, and an
// external id must differ on every transcription (the same one kept for
// the next stream would be refused).
inline bool offered(const QString &key)
{
	return key != QLatin1String("recordedAt") && key != QLatin1String("externalId");
}

// How a capture app asks for a field: "pick" (past values offered),
// "type" (typed fresh each time) or "external" (another program writes
// it: not asked for). VocalStack says which; an API from before it does
// gets the same defaults VocalStack would start from.
inline QString captureOf(const QString &key, const QString &type, const QString &capture)
{
	if (capture == QLatin1String("pick") || capture == QLatin1String("type") ||
	    capture == QLatin1String("external"))
		return capture;
	if (key == QLatin1String("externalId") || key == QLatin1String("externalUrl") ||
	    key == QLatin1String("recordedAt"))
		return QStringLiteral("external");
	if (type == QLatin1String("long_text") || key == QLatin1String("description"))
		return QStringLiteral("type");
	return QStringLiteral("pick");
}

inline bool blank(const QJsonValue &v)
{
	if (v.isNull() || v.isUndefined())
		return true;
	if (v.isString())
		return v.toString().trimmed().isEmpty();
	if (v.isArray())
		return v.toArray().isEmpty();
	return false;
}

inline QString storeKey(const QString &broadcastId)
{
	return broadcastId.isEmpty() ? QStringLiteral("_none") : broadcastId;
}

inline QList<Row> rowsFor(const QString &store, const QString &broadcastId)
{
	QList<Row> out;
	const QJsonArray rows =
		QJsonDocument::fromJson(store.toUtf8()).object().value(storeKey(broadcastId)).toArray();
	for (const QJsonValue r : rows) {
		const QJsonObject o = r.toObject();
		const QString key = o.value("key").toString();
		if (key.isEmpty())
			continue;
		out.append({key, o.value("system").toBool(), o.value("value")});
	}
	return out;
}

inline QString withRows(const QString &store, const QString &broadcastId, const QList<Row> &rows)
{
	QJsonObject all = QJsonDocument::fromJson(store.toUtf8()).object();
	QJsonArray list;
	for (const Row &r : rows)
		list.append(QJsonObject{{"key", r.key}, {"system", r.system}, {"value", r.value}});
	if (list.isEmpty())
		all.remove(storeKey(broadcastId));
	else
		all.insert(storeKey(broadcastId), list);
	return QString::fromUtf8(QJsonDocument(all).toJson(QJsonDocument::Compact));
}

inline void put(QJsonObject &patch, const QString &key, bool system, const QJsonValue &v)
{
	if (system) {
		patch.insert(key, v);
		return;
	}
	QJsonObject custom = patch.value("custom").toObject();
	custom.insert(key, v);
	patch.insert("custom", custom);
}

// The rows filled in, for a new transcription.
inline QJsonObject patchOf(const QList<Row> &rows)
{
	QJsonObject p;
	for (const Row &r : rows)
		if (!blank(r.value))
			put(p, r.key, r.system, r.value);
	return p;
}

// From `before` to `after`, for a transcription that has `before`: what
// changed, and null for what was taken away or emptied.
inline QJsonObject diff(const QList<Row> &before, const QList<Row> &after)
{
	QJsonObject p;
	auto find = [](const QList<Row> &rows, const QString &key) -> const Row * {
		for (const Row &r : rows)
			if (r.key == key)
				return &r;
		return nullptr;
	};
	for (const Row &r : after) {
		const Row *was = find(before, r.key);
		const bool had = was && !blank(was->value), has = !blank(r.value);
		if (has && (!had || was->value != r.value))
			put(p, r.key, r.system, r.value);
		else if (!has && had)
			put(p, r.key, r.system, QJsonValue::Null);
	}
	for (const Row &r : before)
		if (!find(after, r.key) && !blank(r.value))
			put(p, r.key, r.system, QJsonValue::Null);
	return p;
}

// A value as one line of text: a list's items joined by commas.
inline QString text(const QJsonValue &v)
{
	if (v.isString())
		return v.toString();
	if (v.isBool())
		return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
	if (v.isDouble()) {
		const double d = v.toDouble();
		return d == double(qint64(d)) ? QString::number(qint64(d)) : QString::number(d);
	}
	if (v.isArray()) {
		QStringList parts;
		for (const QJsonValue x : v.toArray())
			parts << x.toString();
		return parts.join(QStringLiteral(", "));
	}
	return QString();
}

// How many of a line's items fit in `room` px, in their order: each one's
// width, the gap between two, and the width "+N" takes for the N left out
// (shown after a gap). One at least when there are any: the caller elides
// it to the room left beside its "+N".
inline int fitting(const QList<int> &widths, int gap, const std::function<int(int)> &more, int room)
{
	const int n = int(widths.size());
	int used = 0;
	int k = 0;
	for (int i = 0; i < n; i++) {
		const int next = used + (i ? gap : 0) + widths.at(i);
		// The rest after this one need a "+N" beside it.
		const int tail = i + 1 < n ? gap + more(n - i - 1) : 0;
		if (next + tail > room)
			break;
		used = next;
		k = i + 1;
	}
	return n && !k ? 1 : k;
}

} // namespace metadata
