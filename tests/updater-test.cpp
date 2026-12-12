// The updater installs the newest release, not an older one an earlier
// check (or download) found (src/updater.cpp). GitHub and the installer are
// played by the test. Run with tests/run.sh.
#include "../src/updater.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <cstdarg>
#include <cstdio>

// What the plugin's own build gives the updater.
extern "C" {
const char *PLUGIN_NAME = "vocalstack-obs";
const char *PLUGIN_VERSION = "1.2.5";
void obs_log(int, const char *, ...) {}
}
// The real Api is never reached: the test replaces fetch and fetchFile.
void Api::getUrl(const QString &, Done) {}
void Api::download(const QString &, const QString &, Saved) {}

#if defined(__APPLE__)
static const char *ASSET = "vocalstack-obs-macos.pkg";
#elif defined(_WIN32)
static const char *ASSET = "vocalstack-obs-windows-x64.zip";
#else
static const char *ASSET = "vocalstack-obs-linux-x86_64.deb";
#endif

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

// A release as GitHub's releases/latest answers: the installer's link,
// and its checksum in the notes.
static QJsonDocument release(const QString &tag)
{
	const QByteArray bytes = ("installer " + tag).toUtf8();
	const QString sha = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
	QJsonObject asset{{"name", ASSET}, {"browser_download_url", "https://example.invalid/" + tag + "/" + ASSET}};
	return QJsonDocument(QJsonObject{{"tag_name", tag},
					 {"assets", QJsonArray{asset}},
					 {"body", QStringLiteral("    %1: %2").arg(QString::fromLatin1(ASSET), sha)}});
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	Updater u(nullptr);
	QString githubSays = "1.2.6";
	QStringList asked, downloadedUrls, installed;
	u.fetch = [&](const QString &url, Api::Done done) {
		asked << url;
		done(200, release(githubSays), QString());
	};
	u.fetchFile = [&](const QString &url, const QString &path, Api::Saved done) {
		downloadedUrls << url;
		const QString tag = url.section('/', -2, -2);
		QFile f(path);
		f.open(QIODevice::WriteOnly);
		f.write(("installer " + tag).toUtf8());
		f.close();
		done(200, QString());
	};
	u.runInstaller = [&](const QString &file) {
		QFile f(file);
		f.open(QIODevice::ReadOnly);
		installed << QString::fromUtf8(f.readAll()).section(' ', 1);
	};

	// A check while 1.2.6 was the newest.
	u.check(true);
	check("the check saw 1.2.6", u.latest() == "1.2.6" && u.age() == Updater::Age::Available);

	// 1.2.7 and 1.2.8 come out; then Update now.
	githubSays = "1.2.8";
	u.install();
	check("install asked GitHub again", asked.size() == 2);
	check("it downloaded 1.2.8, not 1.2.6", downloadedUrls.size() == 1 && downloadedUrls[0].contains("/1.2.8/"));
	check("1.2.8 was installed", installed == QStringList({"1.2.8"}));
	check("the dock is told 1.2.8", u.latest() == "1.2.8");

	// A download kept while transcribing (1.2.8) is not installed once 1.2.9
	// is out: the newest is downloaded instead.
	Updater w(nullptr);
	w.fetch = u.fetch;
	w.fetchFile = u.fetchFile;
	w.runInstaller = u.runInstaller;
	bool transcribing = false;
	w.setMayInstall([&]() { return !transcribing; });
	// Update now with 1.2.8 out; a transcription starts during the download:
	// the download is kept, to install once it stops.
	w.fetchFile = [&](const QString &url, const QString &path, Api::Saved done) {
		u.fetchFile(url, path, [&, done](int status, const QString &error) {
			transcribing = true;
			done(status, error);
		});
	};
	githubSays = "1.2.8";
	w.check(true);
	installed.clear();
	w.install();
	check("kept while transcribing: nothing installed yet", installed.isEmpty() && w.step() == Updater::Step::Idle);
	// It stops; 1.2.9 is out by then.
	w.fetchFile = u.fetchFile;
	downloadedUrls.clear();
	githubSays = "1.2.9";
	transcribing = false;
	w.install();
	check("a newer release is downloaded, not the kept one",
	      downloadedUrls.size() == 1 && downloadedUrls[0].contains("/1.2.9/"));
	check("1.2.9 installed", installed == QStringList({"1.2.9"}));

	// Nothing newer than this version: nothing is downloaded.
	Updater n(nullptr);
	n.fetch = u.fetch;
	n.fetchFile = u.fetchFile;
	n.runInstaller = u.runInstaller;
	n.thisVersion = "1.2.9";
	downloadedUrls.clear();
	n.check(true);
	n.install();
	check("already the newest: nothing downloaded", downloadedUrls.isEmpty() && n.age() == Updater::Age::Current);

	// GitHub does not answer at install time: the last check stands.
	Updater o(nullptr);
	o.fetchFile = u.fetchFile;
	o.runInstaller = u.runInstaller;
	bool answer = true;
	o.fetch = [&](const QString &, Api::Done done) {
		if (answer)
			done(200, release("1.2.7"), QString());
		else
			done(0, QJsonDocument(), QStringLiteral("offline"));
	};
	o.check(true);
	answer = false;
	installed.clear();
	o.install();
	check("no answer at install: the checked 1.2.7 installs", installed == QStringList({"1.2.7"}));

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
