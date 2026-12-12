#pragma once

#include "api.hpp"

#include <QJsonDocument>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

// The plugin's releases (GitHub, as the Chrome extension's unpacked
// installs): whether a newer one is out, how old this one is next to it
// (by which part of the version moved: a newer patch is an update, a newer
// minor makes this one deprecated, a newer major unsupported), and
// installing it in one click. macOS runs the installer package into the
// user's Library; Linux installs the .deb with the desktop's permission
// prompt; Windows unpacks the zip and copies it into OBS's plugins once
// OBS quits (its DLL is held while OBS runs).
class Updater : public QObject {
	Q_OBJECT

public:
	enum class Age { Current, Available, Deprecated, Unsupported };
	enum class Step { Idle, Checking, Downloading, Installing, Installed, OnExit };

	explicit Updater(Api *api, QObject *parent = nullptr);

	// Ask GitHub (at most every 8 hours unless `force`).
	void check(bool force = false);
	// Whether an update may be downloaded and installed now: nothing is
	// being transcribed.
	void setMayInstall(std::function<bool()> may) { mayInstall = std::move(may); }
	// Download and install the newest release: GitHub is asked again first,
	// so what installs is the latest now, never an older one a check (or a
	// download) found earlier.
	void install();
	// OBS is quitting: finish a Windows update that waits for it.
	void finishOnExit();
	// Whether OBS can be started again by itself once it has quit: macOS
	// (its .app, through `open`) and Linux (the same program). Not on
	// Windows, where the update is copied in after OBS quits, behind
	// Windows's permission prompt, nor inside Flatpak, Snap or an AppImage.
	static bool canRestart();
	// OBS is quitting and a restart was asked for: a helper that outlives
	// OBS waits for this process to end (at most a minute, then gives up)
	// and starts OBS again with the arguments it was started with.
	static bool restartAfterExit();

	QString latest() const { return latestVersion; }
	Age age() const { return ageOf(latestVersion); }

	// How it reaches GitHub, downloads and runs the installer, and which
	// version this is: replaced by the tests (tests/updater-test.cpp).
	std::function<void(const QString &url, Api::Done done)> fetch;
	std::function<void(const QString &url, const QString &path, Api::Saved done)> fetchFile;
	std::function<void(const QString &file)> runInstaller;
	QString thisVersion;
	Step step() const { return st; }
	// What the dock says, and whether it is a problem.
	QString message() const { return text; }
	// Why the last check got no answer; empty when it did.
	QString checkError() const { return lastCheckError; }
	bool problem() const { return bad; }
	// Whether this platform can install the release itself.
	static bool canInstall();

signals:
	void changed();

private:
	Age ageOf(const QString &latest) const;
	// A releases/latest answer: the newest version and this system's
	// installer and checksum. False when it named no release.
	bool takeRelease(const QJsonDocument &doc, const QString &error);
	// Download the release takeRelease() found, then install it.
	void downloadLatest();
	void say(Step s, const QString &message, bool problem = false);
	void verifyAndInstall(const QString &file);
	void installMac(const QString &file);
	void installLinux(const QString &file);
	void installWindows(const QString &file);

	Api *api;
	std::function<bool()> mayInstall = []() { return true; };
	// Every few minutes: whether 8 hours have passed by the wall clock,
	// which also counts the time a computer slept.
	QTimer again;
	qint64 checkedAt = 0;
	Step st = Step::Idle;
	QString latestVersion, assetUrl, assetSha, text;
	// A release downloaded and checked while something was being
	// transcribed: installed once nothing is.
	QString downloaded, downloadedVersion;
	// Windows: the unpacked release, copied in when OBS quits.
	QString staged;
	bool bad = false;
	QString lastCheckError;
};
