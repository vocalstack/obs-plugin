#include "translator.hpp"

#include "plural.hpp"

#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSet>
#include <QTranslator>

#include <algorithm>
#include <array>

namespace {

// Whose texts these are: the plugin's own classes, and the names its texts
// outside a class go by. Qt asks every translator of the application for
// every tr() in it, and OBS's own windows and other plugins have a "Close",
// a "Name" and a "Clear" too, with words of their own for them.
// tests/translations/check.py holds this list to the source.
const char *const OURS[] = {
	"Api", "AuthPanel", "BroadcastGuide", "CaptionFeed", "CaptionFeeds", "CaptionPainter", "CaptionTrack",
	"CaptionsGuide", "ConnectLogin", "Counted", "Credit", "Cutoff", "Dock", "LanguagePicker", "Languages", "LinkPainter",
	"MetadataPanel", "NativeAuth", "Net", "Painter", "RecordingSubtitles", "SceneHub", "Session", "SettingGuide", "Silence",
	"SocialButtons", "StartPanel", "StreamCaptions", "SupportPanel", "TrackMeterBar", "TrackReader", "TranscriptPanel", "Updater",
	"VocalStackOutput", "WarmPing", "WebSocket", "ui::Callout", "ui::Card", "ui::Disclosure", "ui::ElidedLabel",
	"ui::FitButton", "ui::FoldingRow", "ui::GlyphButton", "ui::IconButton", "ui::InfoButton", "ui::LanguageChip",
	"ui::LinkAudience", "ui::LinkLine", "ui::LinkLines", "ui::LinkWords", "ui::NameLine", "ui::NoteMark", "ui::OptionsLine",
	"ui::ReloadingCombo", "ui::ScriptRow", "ui::Segmented", "ui::SpokenChoice", "ui::Switch", "ui::WorkspaceButton", "ui::WorkspaceMark", "ui::WorkspaceRow",
};

// One language's file, answering the plugin's tr() by the English text: the
// same words are the same thing wherever the interface says them, and which
// of its classes a tr() is called in is nothing a translation file should
// know.
class Catalogue : public QTranslator {
public:
	Catalogue(const QString &locale_, QObject *parent) : QTranslator(parent), locale(locale_)
	{
		for (const char *name : OURS)
			ours.insert(name);
	}

	bool read(const QString &path)
	{
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
			return false;
		const QJsonObject all = QJsonDocument::fromJson(file.readAll()).object();
		for (auto it = all.begin(); it != all.end(); ++it) {
			const QByteArray english = it.key().toUtf8();
			if (it.value().isString()) {
				texts.insert(english, ownDirection(it.value().toString()));
				continue;
			}
			const QJsonObject forms = it.value().toObject();
			std::array<QString, plural::FormCount> byForm;
			for (int f = 0; f < plural::FormCount; f++)
				byForm[size_t(f)] = ownDirection(forms.value(QLatin1String(plural::name(plural::Form(f)))).toString());
			counted.insert(english, byForm);
		}
		return !texts.isEmpty() || !counted.isEmpty();
	}

	// Arabic, Hebrew, Persian and Urdu run right to left, and OBS lays its
	// window out left to right in every language: a button or a list then
	// sets its words as a left-to-right line, which puts a Latin name or a
	// closing sign of theirs at the wrong end ("OBS" before the words that
	// lead up to it, "…" and "↗" at the right). Such a text carries its
	// own direction with it: Unicode's right-to-left embedding around it.
	static QString ownDirection(const QString &text)
	{
		return text.isRightToLeft() ? QChar(0x202B) + text + QChar(0x202C) : text;
	}

	// Called from any thread, for every tr() in OBS: nothing here changes
	// once the file is read.
	QString translate(const char *context, const char *sourceText, const char *which, int n) const override
	{
		if (!sourceText || !*sourceText || !context ||
		    !ours.contains(QByteArray::fromRawData(context, int(qstrlen(context)))))
			return QString();
		const QByteArray english = QByteArray::fromRawData(sourceText, int(qstrlen(sourceText)));
		if (n >= 0) {
			const auto forms = counted.constFind(english);
			if (forms != counted.constEnd()) {
				const QString &text = (*forms)[size_t(plural::form(locale, n))];
				if (!text.isEmpty())
					return text;
				const QString &other = (*forms)[plural::Other];
				return other.isEmpty() ? QString() : other;
			}
		}
		// One English word that is two in another language says which it
		// is: tr("Name", "of a transcript") is "Name|of a transcript"
		// in the file, and plain "Name" where that is not there.
		if (which && *which) {
			const auto its = texts.constFind(english + '|' + which);
			if (its != texts.constEnd() && !its->isEmpty())
				return *its;
		}
		const auto text = texts.constFind(english);
		return text == texts.constEnd() || text->isEmpty() ? QString() : *text;
	}

	bool isEmpty() const override { return texts.isEmpty() && counted.isEmpty(); }

	const QString locale;

private:
	QSet<QByteArray> ours;
	QHash<QByteArray, QString> texts;
	QHash<QByteArray, std::array<QString, plural::FormCount>> counted;
};

Catalogue *catalogue = nullptr;

// A locale OBS can be set to that has no file of its own, and the one read
// for it: the same language under another name, or the nearest written form.
const struct {
	const char *locale, *reads;
} ALIASES[] = {
	{"fil-PH", "tl-PH"},
	{"nn-NO", "nb-NO"},
	{"zh-HK", "zh-TW"},
	{"zh-MO", "zh-TW"},
};

// The file for `locale`: its own, else its alias's, else the first (by
// name) of the same language: "pt-AO" reads pt-BR.json.
QString file_for(const QDir &folder, const QString &locale)
{
	if (folder.exists(locale + QLatin1String(".json")))
		return locale;
	for (const auto &alias : ALIASES)
		if (locale.compare(QLatin1String(alias.locale), Qt::CaseInsensitive) == 0 &&
		    folder.exists(QLatin1String(alias.reads) + QLatin1String(".json")))
			return QLatin1String(alias.reads);
	const QString language = locale.section(QLatin1Char('-'), 0, 0);
	if (language.isEmpty())
		return QString();
	const QStringList same = folder.entryList({language + QLatin1String("-*.json")}, QDir::Files, QDir::Name);
	return same.isEmpty() ? QString() : same.first().chopped(5);
}

}

void install_translations(const QString &locale, const QString &dataFolder)
{
	remove_translations();
	if (!QCoreApplication::instance() || locale.isEmpty() || dataFolder.isEmpty() ||
	    locale.startsWith(QLatin1String("en"), Qt::CaseInsensitive))
		return;
	const QDir folder(QDir(dataFolder).filePath(QStringLiteral("translations")));
	const QString reads = file_for(folder, locale);
	if (reads.isEmpty())
		return;
	auto *read = new Catalogue(reads, nullptr);
	if (!read->read(folder.filePath(reads + QLatin1String(".json")))) {
		delete read;
		return;
	}
	catalogue = read;
	QCoreApplication::installTranslator(catalogue);
}

void remove_translations()
{
	if (!catalogue)
		return;
	if (QCoreApplication::instance())
		QCoreApplication::removeTranslator(catalogue);
	delete catalogue;
	catalogue = nullptr;
}

QString translations_locale()
{
	return catalogue ? catalogue->locale : QString();
}

bool reads_right_to_left()
{
	if (!catalogue)
		return false;
	const QString language = catalogue->locale.section(QLatin1Char('-'), 0, 0);
	for (const char *leftward : {"ar", "he", "fa", "ur"})
		if (language == QLatin1String(leftward))
			return true;
	return false;
}

bool letters_join()
{
	if (!catalogue)
		return false;
	const QString language = catalogue->locale.section(QLatin1Char('-'), 0, 0);
	for (const char *joined : {"ar", "fa", "ur", "hi", "mr", "ne", "bn"})
		if (language == QLatin1String(joined))
			return true;
	return false;
}

double letter_space(double px)
{
	return letters_join() ? 0 : px;
}

QString for_capitals(const QString &text)
{
	if (!catalogue)
		return text;
	const QString language = catalogue->locale.section(QLatin1Char('-'), 0, 0);
	if (language == QLatin1String("tr") || language == QLatin1String("az")) {
		QString dotted = text;
		dotted.replace(QChar(u'i'), QChar(0x0130)).replace(QChar(0x0131), QChar(u'I'));
		return dotted.toUpper();
	}
	if (language == QLatin1String("el")) {
		// Without the accent (a combining acute, once taken apart); the
		// two dots of ϊ and ϋ stay.
		QString bare = text.toUpper().normalized(QString::NormalizationForm_D);
		bare.remove(QChar(0x0301));
		return bare.normalized(QString::NormalizationForm_C);
	}
	return text;
}

QString language_name(const QString &english)
{
	return QCoreApplication::translate("Languages", english.toUtf8().constData());
}

void sort_by_name(QList<QPair<QString, QString>> &languages)
{
	if (!catalogue) {
		std::sort(languages.begin(), languages.end());
		return;
	}
	QCollator order(QLocale(QString(catalogue->locale).replace(QLatin1Char('-'), QLatin1Char('_'))));
	order.setCaseSensitivity(Qt::CaseInsensitive);
	std::sort(languages.begin(), languages.end(), [&order](const QPair<QString, QString> &a, const QPair<QString, QString> &b) {
		const int by = order.compare(a.first, b.first);
		return by != 0 ? by < 0 : a < b;
	});
}
