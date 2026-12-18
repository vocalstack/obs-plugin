// Settings against the real libobs and QtCore: the Preview captions choice
// (showCaptions) is saved, read back, and kept on sign-out. Run with tests/run.sh.
#include "../src/settings.hpp"

#include <obs-module.h>

#include <QDir>
#include <QFile>
#include <cstdio>
#include <cstdlib>

static QString dir;

// The plugin's config folder (obs_module_config_path), here a temporary
// one: no module is loaded.
extern "C" obs_module_t *obs_current_module(void)
{
	return nullptr;
}
extern "C" char *obs_module_get_config_path(obs_module_t *, const char *file)
{
	return bstrdup((dir + "/" + file).toUtf8().constData());
}

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

int main()
{
	dir = QDir::tempPath() + "/vocalstack-settings-test";
	QDir(dir).removeRecursively();
	QDir().mkpath(dir);

	check("no file: Preview on", Settings::load().showCaptions);

	Settings s = Settings::load();
	s.apiKey = "vs_test";
	s.showCaptions = false;
	s.save();
	check("turned off: read back off", !Settings::load().showCaptions);

	// A file from before showCaptions was saved: on.
	QFile f(dir + "/settings.json");
	f.open(QIODevice::WriteOnly);
	f.write(R"({"apiKey":"vs_old"})");
	f.close();
	check("older file: Preview on", Settings::load().showCaptions);

	Settings off;
	off.apiKey = "vs_key";
	off.account = "someone";
	off.transcriptionId = "t1";
	off.showCaptions = false;
	off.audioTrack = 3;
	off.streamCaptions = true;
	const Settings out = off.signedOut();
	check("sign-out keeps Preview off", !out.showCaptions);
	check("sign-out keeps the audio track", out.audioTrack == 3);
	check("sign-out keeps Viewer CC", out.streamCaptions);
	check("sign-out drops the key, account and transcription",
	      out.apiKey.isEmpty() && out.account.isEmpty() && out.transcriptionId.isEmpty());
	Settings on;
	check("sign-out keeps Preview on", on.signedOut().showCaptions);

	// The last language followed: saved, read back, and the person's own
	// (not kept for whoever signs in next).
	Settings l = Settings::load();
	l.lastLanguageSeen = "de";
	l.spokenLanguage = "de";
	l.save();
	check("last language read back", Settings::load().lastLanguageSeen == "de");
	check("an older file has none", [] {
		QFile g(dir + "/settings.json");
		g.open(QIODevice::WriteOnly);
		g.write(R"({"apiKey":"vs_old"})");
		g.close();
		return Settings::load().lastLanguageSeen.isEmpty();
	}());
	check("sign-out forgets the last language", l.signedOut().lastLanguageSeen.isEmpty());
	{
		Settings d;
		d.deviceId = "dev-1";
		check("sign-out keeps the device id", d.signedOut().deviceId == "dev-1");
	}

	// The metadata fields: folded at first, open once opened, and so after
	// signing out.
	{
		check("metadata folded at first", !Settings::load().metadataOpen);
		Settings m = Settings::load();
		m.metadataOpen = true;
		m.save();
		check("metadata open read back", Settings::load().metadataOpen);
		check("sign-out keeps the metadata open", m.signedOut().metadataOpen);
	}

	// The CC languages: several, in their order, As spoken among them.
	{
		Settings c = Settings::load();
		c.streamCaptions = true;
		c.streamCaptionLanguages = {"de", "", "ja"};
		c.streamCaptionLanguage = "de";
		c.streamCaptionDefault = "de";
		c.playerLink = true;
		c.save();
		const Settings back = Settings::load();
		check("CC languages read back in order", back.streamCaptionLanguages == (QStringList{"de", "", "ja"}));
		check("player link choice read back", back.playerLink);
		check("Default CC read back", back.streamCaptionDefault == "de");
		check("sign-out keeps the Default CC", c.signedOut().streamCaptionDefault == "de");
		c.streamCaptionDefault = "";
		c.save();
		check("Default CC As spoken read back (not taken for an older file)",
		      Settings::load().streamCaptionDefault == "");
		check("sign-out keeps the CC languages and the link choice",
		      c.signedOut().streamCaptionLanguages == c.streamCaptionLanguages && c.signedOut().playerLink);
		QFile g(dir + "/settings.json");
		g.open(QIODevice::WriteOnly);
		g.write(R"({"apiKey":"vs_old","streamCaptions":true,"streamCaptionLanguage":"fr"})");
		g.close();
		const Settings old = Settings::load();
		check("an older file: its one CC language", old.streamCaptionLanguages == QStringList{"fr"});
		check("an older file: no player link", !old.playerLink);
		check("an older file: its one CC language is the default", old.streamCaptionDefault == "fr");
		g.open(QIODevice::WriteOnly);
		g.write(R"({"apiKey":"vs_old","streamCaptions":true,"spokenLanguage":"en",)"
			R"("streamCaptionLanguages":[{"code":"ja"},{"code":"pl"},{"code":"de"}]})");
		g.close();
		const Settings list = Settings::load();
		check("1.2.x languages: the default is the first CC can show",
		      list.streamCaptionDefault == "pl" && list.streamCaptionLanguages == (QStringList{"ja", "pl", "de"}));
		g.open(QIODevice::WriteOnly);
		g.write(R"({"apiKey":"vs_old","streamCaptions":false,"streamCaptionLanguage":"fr"})");
		g.close();
		check("an older file with CC off: Default CC off", Settings::load().streamCaptionDefault == "__off__");
	}

	// A file from before saved workspaces: its one key becomes the list's
	// one entry, with its stream key and broadcast, and is saved as such;
	// its icon moves to the workspace's own file.
	{
		QFile g(dir + "/settings.json");
		g.open(QIODevice::WriteOnly);
		g.write(R"({"apiKey":"vs_one","account":"Ana","workspaceId":"w1","workspaceName":"Studio",)"
			R"("streamKeyId":"k1","broadcastId":"b1","workspaceIconVersion":"/i?v=1"})");
		g.close();
		QFile icon(dir + "/workspace-icon.png");
		icon.open(QIODevice::WriteOnly);
		icon.write("png");
		icon.close();
		Settings one = Settings::load();
		check("older file: one saved workspace",
		      one.saved.size() == 1 && one.saved[0].workspace.id == "w1" && one.saved[0].apiKey == "vs_one" &&
			      one.saved[0].streamKeyId == "k1" && one.saved[0].broadcastId == "b1");
		check("older file: its icon is the workspace's",
		      Settings::loadWorkspaceIcon("w1") == "png" && !QFile::exists(dir + "/workspace-icon.png"));
		one.save();
		const Settings back = Settings::load();
		check("saved workspaces read back", back.saved.size() == 1 && back.saved[0].account == "Ana");
		Settings two = back;
		SavedWorkspace other;
		other.workspace.id = "w2";
		other.workspace.name = "Other";
		other.apiKey = "vs_two";
		two.saved << other;
		const Settings out2 = two.signedOut();
		check("sign-out keeps the other saved workspaces, not this one",
		      out2.saved.size() == 1 && out2.saved[0].workspace.id == "w2" && out2.apiKey.isEmpty());
		Settings::saveWorkspaceIcon("w1", QByteArray());
		check("an icon removed", Settings::loadWorkspaceIcon("w1").isEmpty());
	}

	QDir(dir).removeRecursively();
	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
