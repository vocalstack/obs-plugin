#include "settings.hpp"

#include "caption-plan.hpp"
#include "saved-workspaces.hpp"

#include <obs-module.h>
#include <obs.hpp>
#include <util/platform.h>

#include <QFile>
#include <QSaveFile>

static QString path()
{
	char *p = obs_module_config_path("settings.json");
	QString s = QString::fromUtf8(p);
	bfree(p);
	return s;
}

static QString config_path(const QString &file)
{
	char *p = obs_module_config_path(file.toUtf8().constData());
	QString s = QString::fromUtf8(p);
	bfree(p);
	return s;
}

// A workspace's icon file; the id made safe for a file name.
static QString icon_path(const QString &workspaceId)
{
	QString safe;
	for (const QChar c : workspaceId)
		safe += c.isLetterOrNumber() || c == '-' || c == '_' ? c : QChar('_');
	return config_path("workspace-icons/" + safe + ".png");
}

static QString str(obs_data_t *d, const char *name)
{
	return QString::fromUtf8(obs_data_get_string(d, name));
}

Settings Settings::load()
{
	Settings s;
	OBSDataAutoRelease d = obs_data_create_from_json_file_safe(path().toUtf8().constData(), "bak");
	if (!d) {
		// No file: a new install. One that is there and can't be read
		// (nor its backup) is still an install already in use.
		s.captionsPlaced = QFile::exists(path()) || QFile::exists(path() + QStringLiteral(".bak"));
		s.startedByHand = s.captionsPlaced;
		return s;
	}
	obs_data_set_default_bool(d, "followObs", true);
	obs_data_set_default_bool(d, "autoUpdate", true);
	obs_data_set_default_bool(d, "viaConnect", true);
	obs_data_set_default_string(d, "speakerLabels", "off");
	obs_data_set_default_string(d, "latencyMode", "auto");
	obs_data_set_default_int(d, "audioTrack", 1);
	obs_data_set_default_string(d, "subtitles", "srt");
	s.apiKey = str(d, "apiKey");
	s.account = str(d, "account");
	s.viaConnect = obs_data_get_bool(d, "viaConnect");
	s.workspace.id = str(d, "workspaceId");
	s.workspace.name = str(d, "workspaceName");
	s.workspace.personal = obs_data_get_bool(d, "workspacePersonal");
	s.workspace.iconUrl = str(d, "workspaceIconUrl");
	s.workspaceIconVersion = str(d, "workspaceIconVersion");
	s.streamKey = str(d, "streamKey");
	s.streamKeyId = str(d, "streamKeyId");
	s.serverUrl = str(d, "serverUrl");
	s.transcriptionId = str(d, "transcriptionId");
	s.broadcastId = str(d, "broadcastId");
	s.attachedBroadcastId = str(d, "attachedBroadcastId");
	s.spokenLanguage = str(d, "spokenLanguage");
	s.lastLanguageSeen = str(d, "lastLanguageSeen");
	s.oneLanguage = s.spokenLanguage.isEmpty() ? str(d, "oneLanguage") : s.spokenLanguage;
	if (s.oneLanguage.isEmpty())
		s.oneLanguage = s.lastLanguageSeen;
	// A file from before this was kept (1.2.23 and older) has the same empty
	// language for "never touched" and "Auto detect": everybody starts on One
	// language once. Picked after that, it is in the file.
	s.autoDetect = s.spokenLanguage.isEmpty() && obs_data_get_bool(d, "autoDetect");
	s.deviceId = str(d, "deviceId");
	s.captionLanguage = str(d, "captionLanguage");
	s.transcriptionName = str(d, "transcriptionName");
	s.speakerLabels = str(d, "speakerLabels");
	s.latencyMode = str(d, "latencyMode");
	s.locked = obs_data_get_bool(d, "locked");
	s.maxDurationS = int(obs_data_get_int(d, "maxDurationS"));
	s.sendVideo = obs_data_get_bool(d, "sendVideo");
	s.audioTrack = qBound(1, int(obs_data_get_int(d, "audioTrack")), 6);
	s.streamCaptions = obs_data_get_bool(d, "streamCaptions");
	s.streamCaptionLanguage = str(d, "streamCaptionLanguage");
	if (obs_data_has_user_value(d, "streamCaptionLanguages")) {
		OBSDataArrayAutoRelease langs = obs_data_get_array(d, "streamCaptionLanguages");
		for (size_t i = 0, n = obs_data_array_count(langs); i < n; i++) {
			OBSDataAutoRelease item = obs_data_array_item(langs, i);
			const QString code = str(item, "code");
			if (!s.streamCaptionLanguages.contains(code))
				s.streamCaptionLanguages << code;
		}
	} else {
		s.streamCaptionLanguages = {s.streamCaptionLanguage};
	}
	// Earlier versions sent the first chosen language CC can show.
	s.streamCaptionDefault = obs_data_has_user_value(d, "streamCaptionDefault")
					 ? str(d, "streamCaptionDefault")
					 : legacy_cc_default(s.streamCaptions, s.streamCaptionLanguages, s.spokenLanguage);
	s.streamCaptionWas = str(d, "streamCaptionWas");
	s.playerLink = obs_data_get_bool(d, "playerLink");
	if (obs_data_has_user_value(d, "linkLanguages")) {
		OBSDataArrayAutoRelease langs = obs_data_get_array(d, "linkLanguages");
		for (size_t i = 0, n = obs_data_array_count(langs); i < n; i++) {
			OBSDataAutoRelease item = obs_data_array_item(langs, i);
			const QString code = str(item, "code");
			if (!s.linkLanguages.contains(code))
				s.linkLanguages << code;
		}
	} else {
		// From before the link's languages were kept apart.
		s.linkLanguages = legacy_link_languages(
			cc_choice(s.streamCaptions, s.streamCaptionDefault, s.streamCaptionLanguages), s.playerLink,
			s.spokenLanguage);
	}
	s.subtitles = str(d, "subtitles");
	s.subtitleLanguage = str(d, "subtitleLanguage");
	s.followObs = obs_data_get_bool(d, "followObs");
	s.autoUpdate = obs_data_get_bool(d, "autoUpdate");
	s.dockShown = obs_data_get_bool(d, "dockShown");
	// A file from before it was kept: an install already in use.
	s.captionsPlaced = !obs_data_has_user_value(d, "captionsPlaced") || obs_data_get_bool(d, "captionsPlaced");
	s.startedByHand = !obs_data_has_user_value(d, "startedByHand") || obs_data_get_bool(d, "startedByHand");
	s.cutLine1 = str(d, "cutLine1");
	s.cutLine2 = str(d, "cutLine2");
	s.cutButton = str(d, "cutButton");
	s.cutUpgradePlan = str(d, "cutUpgradePlan");
	s.metadata = str(d, "metadata");
	s.metadataOpen = obs_data_get_bool(d, "metadataOpen");
	s.plan = str(d, "plan");
	// A file from before the list: the workspace in use is its one entry.
	s.saved = saved_from_json(str(d, "workspaces"));
	s.saved = saved_list(s);
	// Its icon, from before icons were kept per workspace.
	const QString oldIcon = config_path("workspace-icon.png");
	if (QFile::exists(oldIcon)) {
		if (s.workspace.known() && !QFile::exists(icon_path(s.workspace.id))) {
			char *dir = obs_module_config_path("workspace-icons");
			os_mkdirs(dir);
			bfree(dir);
			QFile::rename(oldIcon, icon_path(s.workspace.id));
		}
		QFile::remove(oldIcon);
	}
	return s;
}

void Settings::save() const
{
	char *dir = obs_module_config_path("");
	os_mkdirs(dir);
	bfree(dir);
	OBSDataAutoRelease d = obs_data_create();
	auto set = [&](const char *name, const QString &v) { obs_data_set_string(d, name, v.toUtf8().constData()); };
	set("apiKey", apiKey);
	set("account", account);
	obs_data_set_bool(d, "viaConnect", viaConnect);
	set("workspaceId", workspace.id);
	set("workspaceName", workspace.name);
	obs_data_set_bool(d, "workspacePersonal", workspace.personal);
	set("workspaceIconUrl", workspace.iconUrl);
	set("workspaceIconVersion", workspaceIconVersion);
	set("streamKey", streamKey);
	set("streamKeyId", streamKeyId);
	set("serverUrl", serverUrl);
	set("transcriptionId", transcriptionId);
	set("broadcastId", broadcastId);
	set("attachedBroadcastId", attachedBroadcastId);
	set("spokenLanguage", spokenLanguage);
	obs_data_set_bool(d, "autoDetect", autoDetect && spokenLanguage.isEmpty());
	set("oneLanguage", spokenLanguage.isEmpty() ? oneLanguage : spokenLanguage);
	set("lastLanguageSeen", lastLanguageSeen);
	set("deviceId", deviceId);
	set("captionLanguage", captionLanguage);
	set("transcriptionName", transcriptionName);
	set("speakerLabels", speakerLabels);
	set("latencyMode", latencyMode);
	obs_data_set_bool(d, "locked", locked);
	obs_data_set_int(d, "maxDurationS", maxDurationS);
	obs_data_set_bool(d, "sendVideo", sendVideo);
	obs_data_set_int(d, "audioTrack", audioTrack);
	obs_data_set_bool(d, "streamCaptions", streamCaptions);
	set("streamCaptionLanguage", streamCaptionLanguage);
	// Set even when empty (As spoken): a file without it is from before.
	obs_data_set_string(d, "streamCaptionDefault", streamCaptionDefault.toUtf8().constData());
	{
		OBSDataArrayAutoRelease langs = obs_data_array_create();
		for (const QString &code : streamCaptionLanguages) {
			OBSDataAutoRelease item = obs_data_create();
			obs_data_set_string(item, "code", code.toUtf8().constData());
			obs_data_array_push_back(langs, item);
		}
		obs_data_set_array(d, "streamCaptionLanguages", langs);
	}
	set("streamCaptionWas", streamCaptionWas);
	{
		// Set even when empty: a file without it is from before.
		OBSDataArrayAutoRelease langs = obs_data_array_create();
		for (const QString &code : linkLanguages) {
			OBSDataAutoRelease item = obs_data_create();
			obs_data_set_string(item, "code", code.toUtf8().constData());
			obs_data_array_push_back(langs, item);
		}
		obs_data_set_array(d, "linkLanguages", langs);
	}
	obs_data_set_bool(d, "playerLink", playerLink);
	set("subtitles", subtitles);
	set("subtitleLanguage", subtitleLanguage);
	obs_data_set_bool(d, "followObs", followObs);
	obs_data_set_bool(d, "autoUpdate", autoUpdate);
	obs_data_set_bool(d, "dockShown", dockShown);
	obs_data_set_bool(d, "captionsPlaced", captionsPlaced);
	obs_data_set_bool(d, "startedByHand", startedByHand);
	set("cutLine1", cutLine1);
	set("cutLine2", cutLine2);
	set("cutButton", cutButton);
	set("cutUpgradePlan", cutUpgradePlan);
	set("metadata", metadata);
	obs_data_set_bool(d, "metadataOpen", metadataOpen);
	set("plan", plan);
	set("workspaces", saved_to_json(saved_list(*this)));
	obs_data_save_json_safe(d, path().toUtf8().constData(), "tmp", "bak");
}

Settings Settings::signedOut() const
{
	Settings s;
	s.deviceId = deviceId;
	s.sendVideo = sendVideo;
	s.followObs = followObs;
	s.speakerLabels = speakerLabels;
	s.latencyMode = latencyMode;
	s.autoUpdate = autoUpdate;
	s.transcriptionName = transcriptionName;
	s.audioTrack = audioTrack;
	s.streamCaptions = streamCaptions;
	s.streamCaptionLanguage = streamCaptionLanguage;
	s.streamCaptionLanguages = streamCaptionLanguages;
	s.streamCaptionDefault = streamCaptionDefault;
	s.streamCaptionWas = streamCaptionWas;
	s.linkLanguages = linkLanguages;
	s.playerLink = playerLink;
	s.subtitles = subtitles;
	s.subtitleLanguage = subtitleLanguage;
	s.captionsPlaced = captionsPlaced;
	s.startedByHand = startedByHand;
	s.metadataOpen = metadataOpen;
	for (const SavedWorkspace &w : saved_list(*this))
		if (w.workspace.id != workspace.id)
			s.saved << w;
	return s;
}

QByteArray Settings::loadWorkspaceIcon(const QString &workspaceId)
{
	if (workspaceId.isEmpty())
		return QByteArray();
	QFile f(icon_path(workspaceId));
	return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void Settings::saveWorkspaceIcon(const QString &workspaceId, const QByteArray &png)
{
	if (workspaceId.isEmpty())
		return;
	if (png.isEmpty()) {
		QFile::remove(icon_path(workspaceId));
		return;
	}
	char *dir = obs_module_config_path("workspace-icons");
	os_mkdirs(dir);
	bfree(dir);
	QSaveFile f(icon_path(workspaceId));
	if (f.open(QIODevice::WriteOnly) && f.write(png) == png.size())
		f.commit();
}
