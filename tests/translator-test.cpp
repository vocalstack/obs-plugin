// The interface in OBS's language (src/translator.cpp, src/counted.hpp): a
// file of translations is read, English text finds its translation and a
// counted string the plural form for its number; what the file has not stays
// English; and nothing is left with the application once it is removed. Run
// with tests/run.sh.
#include "../src/counted.hpp"
#include "../src/translator.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QObject>
#include <QTemporaryDir>

#include <cstdio>

static int failures = 0;

static void eq(const char *what, const QString &got, const char *want)
{
	const bool ok = got == QString::fromUtf8(want);
	std::printf("%s %s: \"%s\"%s%s\n", ok ? "ok  " : "FAIL", what, got.toUtf8().constData(), ok ? "" : " want ",
		    ok ? "" : want);
	if (!ok)
		failures++;
}

static void write(const QString &path, const char *json)
{
	QFile file(path);
	if (file.open(QIODevice::WriteOnly))
		file.write(json);
}

// As a text of the dock's is asked for.
static QString ours(const char *english)
{
	return QCoreApplication::translate("Dock", english);
}

static QString hours(int n)
{
	return counted("1 hour", "%n hours", n);
}

int main(int argc, char **argv)
{
	// Before there is an application, as in the other tests: English as written.
	eq("no application, one", hours(1), "1 hour");
	eq("no application, many", hours(8), "8 hours");

	QCoreApplication app(argc, argv);
	QTemporaryDir data;
	QDir(data.path()).mkpath("translations");
	const QString folder = data.path() + "/translations/";
	write(folder + "ru-RU.json", R"({
		"Start captions": "Начать субтитры",
		"Cancel": "Отмена",
		"Translate: %1": "Перевод: %1",
		"%n hours": { "one": "%n час", "few": "%n часа", "many": "%n часов" },
		"Script · %Ln words": { "one": "Сценарий · %Ln слово", "few": "Сценарий · %Ln слова", "many": "Сценарий · %Ln слов" },
		"Opened %1 · %n messages": { "one": "Открыт %1 · %n сообщение", "few": "Открыт %1 · %n сообщения", "many": "Открыт %1 · %n сообщений" },
		"Name": "Имя",
		"Name|of a file": "Название",
		"Spanish": "Испанский",
		"Arabic": "Арабский",
		"Empty": ""
	})");
	write(folder + "ja-JP.json", R"({ "%n hours": "%n時間", "%n minutes": { "other": "%n分" } })");
	write(folder + "tl-PH.json", R"({ "Start captions": "Simulan ang mga caption" })");
	write(folder + "pt-BR.json", R"({ "Start captions": "Iniciar legendas" })");
	write(folder + "pt-PT.json", R"({ "Start captions": "Iniciar as legendas" })");
	write(folder + "zh-TW.json", R"({ "Start captions": "開始字幕" })");
	write(folder + "es-ES.json", R"({ "Arabic": "Árabe", "Bulgarian": "Búlgaro", "Czech": "Checo" })");
	write(folder + "he-IL.json", R"({ "Start with OBS": "התחלה עם OBS", "Dashboard ↗": "לוח בקרה ↗", "SRT + VTT": "SRT + VTT" })");
	write(folder + "xx-XX.json", "not a table");

	// English: nothing is read, nothing installed.
	install_translations("en-US", data.path());
	eq("en-US reads no file", translations_locale(), "");
	eq("en-US", ours("Start captions"), "Start captions");
	eq("en-US, one", hours(1), "1 hour");
	eq("en-US, many", hours(2), "2 hours");
	eq("en-US, a counted string with a name in it", counted("Opened %1 · 1 message", "Opened %1 · %n messages", 1).arg("today"),
	   "Opened today · 1 message");

	install_translations("ru-RU", data.path());
	QLocale::setDefault(QLocale(QLocale::Russian, QLocale::Russia));
	eq("ru-RU is read", translations_locale(), "ru-RU");
	eq("a string", ours("Start captions"), "Начать субтитры");
	eq("whichever of its classes asks", QCoreApplication::translate("StartPanel", "Start captions"), "Начать субтитры");
	eq("one in a namespace too", QCoreApplication::translate("ui::Callout", "Cancel"), "Отмена");
	eq("a placeholder", ours("Translate: %1").arg("Español"), "Перевод: Español");
	eq("one not in the file", ours("Stop captions"), "Stop captions");
	eq("an empty translation is none", ours("Empty"), "Empty");
	eq("a word with two meanings, the one", QCoreApplication::translate("Dock", "Name"), "Имя");
	eq("the other", QCoreApplication::translate("Dock", "Name", "of a file"), "Название");
	eq("a meaning not in the file is the plain word's", QCoreApplication::translate("Dock", "Name", "of a dog"), "Имя");
	eq("Qt's own buttons are left alone", QCoreApplication::translate("QPlatformTheme", "Cancel"), "Cancel");
	eq("OBS's windows are left alone", QCoreApplication::translate("OBSBasicSettings", "Cancel"), "Cancel");
	eq("and a class that has no name of its own", QObject::tr("Cancel"), "Cancel");
	eq("1", hours(1), "1 час");
	eq("2", hours(2), "2 часа");
	eq("5", hours(5), "5 часов");
	eq("11", hours(11), "11 часов");
	eq("21", hours(21), "21 час");
	eq("24", hours(24), "24 часа");
	eq("a counted string not in the file, one", counted("1 minute", "%n minutes", 1), "1 minute");
	eq("a counted string not in the file, many", counted("1 minute", "%n minutes", 90), "90 minutes");
	eq("the number as the language writes it", counted("Script · 1 word", "Script · %Ln words", 1234),
	   QString::fromUtf8("Сценарий · %1 слова").arg(QLocale().toString(1234)).toUtf8().constData());
	eq("a counted string with a name in it",
	   counted("Opened %1 · 1 message", "Opened %1 · %n messages", 3).arg("сегодня"), "Открыт сегодня · 3 сообщения");
	eq("a language's name", language_name("Spanish"), "Испанский");
	eq("a language's name not in the file", language_name("Klingon"), "Klingon");

	// One form for every number, written either way.
	install_translations("ja-JP", data.path());
	eq("ja-JP, 1", hours(1), "1時間");
	eq("ja-JP, 8", hours(8), "8時間");
	eq("ja-JP, other", counted("1 minute", "%n minutes", 90), "90分");

	// A locale with no file of its own.
	install_translations("fil-PH", data.path());
	eq("fil-PH reads tl-PH", translations_locale(), "tl-PH");
	install_translations("pt-PT", data.path());
	eq("pt-PT has its own", ours("Start captions"), "Iniciar as legendas");
	install_translations("pt-AO", data.path());
	eq("another Portuguese reads the first", translations_locale(), "pt-BR");
	install_translations("zh-HK", data.path());
	eq("zh-HK reads Traditional", translations_locale(), "zh-TW");
	install_translations("ka-GE", data.path());
	eq("a language with no file", translations_locale(), "");
	eq("stays English", ours("Start captions"), "Start captions");
	install_translations("xx-XX", data.path());
	eq("a file that is no table", translations_locale(), "");
	install_translations("ru-RU", data.path() + "/nowhere");
	eq("no data folder", translations_locale(), "");

	// A right-to-left text keeps its direction in a window laid out left to right.
	install_translations("he-IL", data.path());
	eq("Hebrew carries its direction", ours("Start with OBS"), "\u202Bהתחלה עם OBS\u202C");
	eq("with its arrow", ours("Dashboard ↗"), "\u202Bלוח בקרה ↗\u202C");
	eq("Latin letters alone need none", ours("SRT + VTT"), "SRT + VTT");

	// Headings drawn in capitals.
	write(folder + "tr-TR.json", R"({ "Start captions": "Altyazıları başlat" })");
	write(folder + "el-GR.json", R"({ "Start captions": "Έναρξη υποτίτλων" })");
	install_translations("tr-TR", data.path());
	eq("Turkish capitals keep their dots", for_capitals(QString::fromUtf8("Konuşulan dil, ışık")), "KONUŞULAN DİL, IŞIK");
	install_translations("el-GR", data.path());
	eq("Greek capitals take no accent", for_capitals(QString::fromUtf8("Γλώσσα ομιλίας, Υποστήριξη, προϊόν")), "ΓΛΩΣΣΑ ΟΜΙΛΙΑΣ, ΥΠΟΣΤΗΡΙΞΗ, ΠΡΟΪΟΝ");
	install_translations("ru-RU", data.path());
	eq("other languages' words are left to the font", for_capitals(QString::fromUtf8("Язык речи")), "Язык речи");

	// Names in the language's own order.
	install_translations("es-ES", data.path());
	QList<QPair<QString, QString>> names{{language_name("Czech"), "cs"}, {language_name("Bulgarian"), "bg"}, {language_name("Arabic"), "ar"}};
	sort_by_name(names);
	eq("accents sort with their letters", names[0].first + ", " + names[1].first + ", " + names[2].first, "Árabe, Búlgaro, Checo");

	// Removed: English again, and nothing of the plugin left behind.
	install_translations("ru-RU", data.path());
	remove_translations();
	eq("removed", ours("Start captions"), "Start captions");
	eq("removed, one", hours(1), "1 hour");
	eq("removed, the locale", translations_locale(), "");
	remove_translations();
	QList<QPair<QString, QString>> plain{{"b", "2"}, {"B", "1"}, {"a", "3"}};
	sort_by_name(plain);
	eq("English order is as it was", plain[0].first + plain[1].first + plain[2].first, "Bab");

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
