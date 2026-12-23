#pragma once

#include "metadata.hpp"

#include <QHash>
#include <QJsonObject>
#include <QPointer>
#include <QStringList>
#include <QWidget>

class Api;
class MetadataSummary;
struct Settings;
namespace ui {
class Disclosure;
}
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;
class QVBoxLayout;

// METADATA, under the broadcast: details saved with each stream (event,
// location, the workspace's own fields), kept for each broadcast. Fields
// used on recent transcriptions come first when adding one, their values
// offered as you type; a new field can be made here too.
class MetadataPanel : public QWidget {
	Q_OBJECT

public:
	MetadataPanel(Api *api, Settings *settings, QWidget *parent = nullptr);

	// The workspace's fields and the values recent transcriptions have:
	// on sign-in, and when the list of fields opens after a while.
	void reload();
	// The rows kept for settings->broadcastId.
	void showBroadcast();
	// Those of settings->broadcastId, if it is not the broadcast shown.
	void follow();
	// Another workspace: nothing of the last one's fields or values.
	void reset();
	// A value still being typed, kept (before a start).
	void commitPending();

signals:
	// A row added, changed or taken away (already in the settings).
	void edited();

protected:
	void resizeEvent(QResizeEvent *event) override;

private:
	// + Add field in the words its heading's line has room for.
	void fitHead();
	QWidget *headRow = nullptr;
	QLabel *headName = nullptr;

	struct Field {
		QString id, key, label, type;
		QStringList options;
		bool system = false;
		QString capture; // pick, type or external
		QString description, iconSvg; // VocalStack's, when it gives them
	};

	void openAddMenu();
	void addField(const Field &f);
	void removeRow(const QString &key);
	void setValue(const QString &key, const QJsonValue &v);
	void rebuild();
	bool used(const QString &key) const;
	int usesOf(const QString &key) const;
	QString captureOf(const QString &key) const;
	void loadValues();
	void loadTypes();
	void builtInTypes();
	void showTypeNote();
	void dropExternal();
	void showRemove(const QString &key, bool shown);
	QList<metadata::Row> shownRows() const;
	void rebuildUnlessTyping();
	// Folded: the one line in place of the rows; open: the rows.
	void setOpen(bool open);
	void showFolded();
	void showSummary();
	QWidget *makeEditor(const Field &f, const QJsonValue &value);
	Field fieldOf(const QString &key, bool system) const;
	void save();
	void openNewField();
	void createField();
	static QString humanize(const QString &key);

	Api *api;
	Settings *settings;
	QVBoxLayout *rowsLayout;
	QLabel *emptyNote;
	QToolButton *addButton;
	QPushButton *closeButton;
	ui::Disclosure *foldButton;
	MetadataSummary *summary;
	// The new field form, in the panel.
	QWidget *newForm;
	QLineEdit *newName = nullptr, *newOptions = nullptr;
	QComboBox *newType;
	QLabel *newError = nullptr, *newTypeNote = nullptr;
	QHash<QString, bool> typeHasOptions; // VocalStack's types
	QPushButton *newCreate;

	QList<Field> fields; // in the workspace's order
	bool fieldsLoaded = false;
	qint64 loadedAt = 0;
	int loadAsk = 0;
	// Values recent transcriptions have, most recent first; how many
	// of them have each field. VocalStack's own count and values, over
	// every transcription, take their place once it gives them.
	QHash<QString, QStringList> pastValues;
	QHash<QString, int> uses;
	bool counted = false; // VocalStack gave each field's uses
	QHash<QString, int> allUses;
	QHash<QString, QStringList> values; // by key, the most used first
	QHash<QString, bool> pastSystem; // a system field, or under custom
	QList<metadata::Row> rows;
	QString shownBroadcast; // the broadcast rows are kept for
	QHash<QString, QPointer<QToolButton>> removeButtons;
	QString focusKey; // a row just added: its editor takes the focus
};
