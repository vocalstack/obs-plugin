#include "saved-workspaces.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

SavedWorkspace saved_current(const Settings &s)
{
	SavedWorkspace w;
	w.workspace = s.workspace;
	w.apiKey = s.apiKey;
	w.account = s.account;
	w.viaConnect = s.viaConnect;
	w.iconVersion = s.workspaceIconVersion;
	w.plan = s.plan;
	w.streamKey = s.streamKey;
	w.streamKeyId = s.streamKeyId;
	w.serverUrl = s.serverUrl;
	w.transcriptionId = s.transcriptionId;
	w.broadcastId = s.broadcastId;
	w.attachedBroadcastId = s.attachedBroadcastId;
	w.metadata = s.metadata;
	w.maxDurationS = s.maxDurationS;
	return w;
}

void saved_restore(Settings &s, const SavedWorkspace &w)
{
	s.workspace = w.workspace;
	s.apiKey = w.apiKey;
	s.account = w.account;
	s.viaConnect = w.viaConnect;
	s.workspaceIconVersion = w.iconVersion;
	s.plan = w.plan;
	s.streamKey = w.streamKey;
	s.streamKeyId = w.streamKeyId;
	s.serverUrl = w.serverUrl;
	s.transcriptionId = w.transcriptionId;
	s.broadcastId = w.broadcastId;
	s.attachedBroadcastId = w.attachedBroadcastId;
	s.metadata = w.metadata;
	s.maxDurationS = w.maxDurationS;
}

void saved_clear(Settings &s)
{
	saved_restore(s, SavedWorkspace());
}

QList<SavedWorkspace> saved_list(const Settings &s)
{
	QList<SavedWorkspace> list;
	for (const SavedWorkspace &w : s.saved)
		if (w.workspace.known() && !w.apiKey.isEmpty() && w.workspace.id != s.workspace.id)
			list << w;
	if (!s.apiKey.isEmpty() && s.workspace.known())
		list << saved_current(s);
	std::stable_sort(list.begin(), list.end(), [](const SavedWorkspace &a, const SavedWorkspace &b) {
		if (a.workspace.personal != b.workspace.personal)
			return a.workspace.personal;
		return QString::localeAwareCompare(a.workspace.name, b.workspace.name) < 0;
	});
	return list;
}

const SavedWorkspace *saved_find(const QList<SavedWorkspace> &list, const QString &id)
{
	for (const SavedWorkspace &w : list)
		if (w.workspace.id == id)
			return &w;
	return nullptr;
}

bool saved_switch(Settings &s, const QString &id)
{
	const QList<SavedWorkspace> list = saved_list(s);
	const SavedWorkspace *to = saved_find(list, id);
	if (!to)
		return false;
	const SavedWorkspace next = *to;
	s.saved = list;
	saved_restore(s, next);
	return true;
}

bool saved_forget(Settings &s, const QString &id, SavedWorkspace *gone)
{
	if (id.isEmpty() || id == s.workspace.id)
		return false;
	QList<SavedWorkspace> list = saved_list(s);
	for (int i = 0; i < list.size(); i++)
		if (list[i].workspace.id == id) {
			if (gone)
				*gone = list[i];
			list.removeAt(i);
			s.saved = list;
			return true;
		}
	return false;
}

bool saved_leave(Settings &s)
{
	QList<SavedWorkspace> list = saved_list(s);
	list.erase(std::remove_if(list.begin(), list.end(),
				  [&](const SavedWorkspace &w) { return w.workspace.id == s.workspace.id; }),
		   list.end());
	s.saved = list;
	if (list.isEmpty())
		return false;
	saved_restore(s, list.first());
	return true;
}

QString saved_to_json(const QList<SavedWorkspace> &list)
{
	QJsonArray out;
	for (const SavedWorkspace &w : list) {
		QJsonObject o{{"id", w.workspace.id},
			      {"name", w.workspace.name},
			      {"personal", w.workspace.personal},
			      {"iconUrl", w.workspace.iconUrl},
			      {"apiKey", w.apiKey},
			      {"account", w.account},
			      {"viaConnect", w.viaConnect},
			      {"iconVersion", w.iconVersion},
			      {"plan", w.plan},
			      {"streamKey", w.streamKey},
			      {"streamKeyId", w.streamKeyId},
			      {"serverUrl", w.serverUrl},
			      {"transcriptionId", w.transcriptionId},
			      {"broadcastId", w.broadcastId},
			      {"attachedBroadcastId", w.attachedBroadcastId},
			      {"metadata", w.metadata},
			      {"maxDurationS", w.maxDurationS}};
		out.append(o);
	}
	return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

QList<SavedWorkspace> saved_from_json(const QString &json)
{
	QList<SavedWorkspace> list;
	for (const QJsonValue v : QJsonDocument::fromJson(json.toUtf8()).array()) {
		const QJsonObject o = v.toObject();
		SavedWorkspace w;
		w.workspace.id = o.value("id").toString();
		w.workspace.name = o.value("name").toString();
		w.workspace.personal = o.value("personal").toBool();
		w.workspace.iconUrl = o.value("iconUrl").toString();
		w.apiKey = o.value("apiKey").toString();
		w.account = o.value("account").toString();
		w.viaConnect = o.value("viaConnect").toBool(true);
		w.iconVersion = o.value("iconVersion").toString();
		w.plan = o.value("plan").toString();
		w.streamKey = o.value("streamKey").toString();
		w.streamKeyId = o.value("streamKeyId").toString();
		w.serverUrl = o.value("serverUrl").toString();
		w.transcriptionId = o.value("transcriptionId").toString();
		w.broadcastId = o.value("broadcastId").toString();
		w.attachedBroadcastId = o.value("attachedBroadcastId").toString();
		w.metadata = o.value("metadata").toString();
		w.maxDurationS = o.value("maxDurationS").toInt();
		if (w.workspace.known() && !w.apiKey.isEmpty() && !saved_find(list, w.workspace.id))
			list << w;
	}
	return list;
}
