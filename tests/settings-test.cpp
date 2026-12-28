// Settings against the real libobs and QtCore: saved, read back, and what
// signing out keeps. Run with tests/run.sh.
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

	// A file from when the dock had My preview: the rest of it is read as
	// before, and what was My preview's goes with the next save.
	QFile f(dir + "/settings.json");
	f.open(QIODevice::WriteOnly);
	f.write(R"({"apiKey":"vs_old","captionLanguage":"es","showCaptions":true,"captionBackground":"#80112233"})");
	f.close();
	Settings s = Settings::load();
	check("a file with My preview's settings: the others are read", s.apiKey == "vs_old" && s.captionLanguage == "es");
	s.save();
	f.open(QIODevice::ReadOnly);
	const QByteArray saved = f.readAll();
	f.close();
	check("saved again: My preview's are gone, the language kept",
	      !saved.contains("showCaptions") && !saved.contains("captionBackground") && saved.contains("captionLanguage"));

	Settings off;
	off.apiKey = "vs_key";
	off.account = "someone";
	off.transcriptionId = "t1";
	off.audioTrack = 3;
	off.streamCaptions = true;
	const Settings out = off.signedOut();
	check("sign-out keeps the audio track", out.audioTrack == 3);
	check("sign-out keeps Viewer CC", out.streamCaptions);
	check("sign-out drops the key, account and transcription",
	      out.apiKey.isEmpty() && out.account.isEmpty() && out.transcriptionId.isEmpty());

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

	// Auto detect only where someone picked it.
	{
		auto from = [](const char *json) {
			QFile g(dir + "/settings.json");
			g.open(QIODevice::WriteOnly);
			g.write(json);
			g.close();
			return Settings::load();
		};
		check("a new install has not picked Auto detect", !Settings().autoDetect);
		Settings s = from(R"({"apiKey":"vs_key"})");
		s.setSpoken("de");
		s.save();
		check("a language read back", Settings::load().spokenLanguage == "de" && !Settings::load().autoDetect);
		s.setSpoken("");
		s.save();
		const Settings back = Settings::load();
		check("Auto detect, picked, read back", back.spokenLanguage.isEmpty() && back.autoDetect);
		check("and the language before it, for One language", back.oneLanguage == "de");
		const Settings gone = back.signedOut();
		check("sign-out forgets Auto detect and the language before it", !gone.autoDetect && gone.oneLanguage.isEmpty());
		s = from(R"({"apiKey":"vs_key","spokenLanguage":"","autoDetect":false})");
		check("an empty language that nobody picked is not Auto detect", s.spokenLanguage.isEmpty() && !s.autoDetect);
		s = from(R"({"apiKey":"vs_key","spokenLanguage":"en","autoDetect":true})");
		check("a language is a language", !s.autoDetect);
		// 1.2.23 and older kept no word of it.
		s = from(R"({"apiKey":"vs_old","spokenLanguage":""})");
		check("an older file with no language: not on Auto detect any more", !s.autoDetect);
		s = from(R"({"apiKey":"vs_old","spokenLanguage":"","lastLanguageSeen":"de"})");
		check("nor one that was set to Auto detect by hand: everybody moves once", !s.autoDetect);
		check("to the last language transcribed", s.oneLanguage == "de");
		s = from(R"({"apiKey":"vs_old","spokenLanguage":"it","lastLanguageSeen":"de"})");
		check("an older file with a language keeps it", s.spokenLanguage == "it" && !s.autoDetect && s.oneLanguage == "it");
		from(R"({"apiKey":"vs_old"})");
	}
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

	{
		// Captions put on the video at the first Start: still to do only
		// for a new install, which has no settings file.
		for (const char *name : {"/settings.json", "/settings.json.bak", "/settings.json.tmp"})
			QFile::remove(dir + name);
		check("no file: the captions were never placed", !Settings::load().captionsPlaced);
		Settings fresh = Settings::load();
		fresh.apiKey = "vs_new";
		fresh.save();
		check("a new install's own file: still never placed", !Settings::load().captionsPlaced);
		fresh.captionsPlaced = true;
		fresh.save();
		check("placed: read back", Settings::load().captionsPlaced);
		check("sign-out keeps that they were placed", fresh.signedOut().captionsPlaced);
		Settings never;
		check("sign-out keeps that they never were", !never.signedOut().captionsPlaced);
		QFile h(dir + "/settings.json");
		h.open(QIODevice::WriteOnly);
		h.write(R"({"apiKey":"vs_old","dockShown":true})");
		h.close();
		check("a file from before the first-Start rule: taken as placed", Settings::load().captionsPlaced);
		// A file that is there but can't be read (and no backup that can) is still an install in use.
		for (const char *name : {"/settings.json", "/settings.json.bak", "/settings.json.tmp"})
			QFile::remove(dir + name);
		QFile bad(dir + "/settings.json");
		bad.open(QIODevice::WriteOnly);
		bad.write("{\"apiKey\": \"vs_cut_sho");
		bad.close();
		check("a file that can't be read: taken as placed", Settings::load().captionsPlaced);
		bad.open(QIODevice::WriteOnly | QIODevice::Truncate);
		bad.close();
		check("an empty file: taken as placed", Settings::load().captionsPlaced);
		QFile::remove(dir + "/settings.json");
		QFile bak(dir + "/settings.json.bak");
		bak.open(QIODevice::WriteOnly);
		bak.write("not json");
		bak.close();
		check("only a backup that can't be read: taken as placed", Settings::load().captionsPlaced);
		// (libobs puts a backup it tries in the file's place.)
		for (const char *name : {"/settings.json", "/settings.json.bak", "/settings.json.tmp"})
			QFile::remove(dir + name);
		check("no file again: never placed", !Settings::load().captionsPlaced);
	}

	{
		// Captions start with OBS only once they were started by hand:
		// still to come only for a new install, which has no settings file.
		for (const char *name : {"/settings.json", "/settings.json.bak", "/settings.json.tmp"})
			QFile::remove(dir + name);
		check("no file: captions were never started by hand", !Settings::load().startedByHand);
		Settings fresh = Settings::load();
		check("a new install keeps the mode it starts in: with OBS, once started by hand", fresh.followObs);
		fresh.apiKey = "vs_new";
		fresh.save();
		check("a new install's own file: still never started by hand", !Settings::load().startedByHand);
		check("and its mode is as it was", Settings::load().followObs);
		fresh.startedByHand = true;
		fresh.save();
		check("started by hand: read back", Settings::load().startedByHand);
		check("sign-out keeps that they were started by hand", fresh.signedOut().startedByHand);
		Settings never;
		check("sign-out keeps that they never were", !never.signedOut().startedByHand);
		QFile h(dir + "/settings.json");
		h.open(QIODevice::WriteOnly);
		h.write(R"({"apiKey":"vs_old","dockShown":true,"captionsPlaced":false})");
		h.close();
		check("a file from before the rule: an install in use, captions start with OBS as before",
		      Settings::load().startedByHand && Settings::load().followObs);
		check("and what it says of the captions on the video stays its own", !Settings::load().captionsPlaced);
		for (const char *name : {"/settings.json", "/settings.json.bak", "/settings.json.tmp"})
			QFile::remove(dir + name);
		QFile bad(dir + "/settings.json");
		bad.open(QIODevice::WriteOnly);
		bad.write("{\"apiKey\": \"vs_cut_sho");
		bad.close();
		check("a file that can't be read: an install in use", Settings::load().startedByHand);
		for (const char *name : {"/settings.json", "/settings.json.bak", "/settings.json.tmp"})
			QFile::remove(dir + name);
		check("no file again: never started by hand", !Settings::load().startedByHand);
	}

	{
		// The viewer link's languages are kept apart from closed captions': a language may be both.
		for (const char *name : {"/settings.json", "/settings.json.bak", "/settings.json.tmp"})
			QFile::remove(dir + name);
		Settings both;
		both.apiKey = "vs_key";
		both.streamCaptions = true;
		both.streamCaptionDefault = "fr";
		both.streamCaptionLanguages = {"fr", "ja"};
		both.linkLanguages = {"fr", "ja"};
		both.streamCaptionWas = "de";
		both.playerLink = true;
		both.save();
		Settings back = Settings::load();
		check("link languages: read back, closed captions' own among them", back.linkLanguages == (QStringList{"fr", "ja"}));
		check("the language closed captions had: read back", back.streamCaptionWas == "de");
		check("sign-out keeps both", back.signedOut().linkLanguages == (QStringList{"fr", "ja"}) && back.signedOut().streamCaptionWas == "de");
		both.linkLanguages.clear();
		both.save();
		check("no link languages, saved so: none read back (not taken from the older list)", Settings::load().linkLanguages.isEmpty());
		// A file from before they were kept apart: those besides closed captions' language.
		QFile old(dir + "/settings.json");
		old.open(QIODevice::WriteOnly | QIODevice::Truncate);
		old.write(R"({"apiKey":"vs_old","streamCaptions":true,"streamCaptionDefault":"de",)"
			  R"("streamCaptionLanguages":[{"code":"de"},{"code":"ja"},{"code":"fr"}],"playerLink":true})");
		old.close();
		back = Settings::load();
		check("older file: the link's languages are those besides closed captions'", back.linkLanguages == (QStringList{"ja", "fr"}));
		check("older file: closed captions as they were", back.streamCaptions && back.streamCaptionDefault == "de" && back.playerLink);
		// Its link was made because As spoken (Russian) could not show: Russian is now the link's language.
		old.open(QIODevice::WriteOnly | QIODevice::Truncate);
		old.write(R"({"apiKey":"vs_old","spokenLanguage":"ru","streamCaptions":true,"streamCaptionDefault":"",)"
			  R"("streamCaptionLanguages":[{"code":""}],"playerLink":true})");
		old.close();
		check("older file, a link made for a spoken language closed captions can't show: on the link", Settings::load().linkLanguages == QStringList{"ru"});
		old.open(QIODevice::WriteOnly | QIODevice::Truncate);
		old.write(R"({"apiKey":"vs_old","spokenLanguage":"ru","streamCaptions":true,"streamCaptionDefault":"",)"
			  R"("streamCaptionLanguages":[{"code":""}],"playerLink":false})");
		old.close();
		check("older file, no link was made: none on the link", Settings::load().linkLanguages.isEmpty());
	}

	QDir(dir).removeRecursively();
	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
