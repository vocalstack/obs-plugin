#pragma once

#include <QColor>
#include <QList>
#include <QStringList>
#include <QWidget>

#include <optional>

class Api;
class QToolButton;

// "or continue with" over one row of equal tiles, the marks of Google,
// Apple, Microsoft and GitHub (SOCIAL_PROVIDERS, the dashboard's own
// drawings); the dock opens the browser for the one chosen.
class SocialButtons : public QWidget {
	Q_OBJECT

public:
	explicit SocialButtons(Api *api, QWidget *parent = nullptr);

	// While the browser signs in: the tile of `id` shows it is opening and
	// the others are off (all off for Continue in your browser, `id`
	// empty); all ready again when `waiting` is false.
	void setWaiting(bool waiting, const QString &id = QString());
	void setWanted(bool wanted);

signals:
	// A SOCIAL_PROVIDERS id, for ConnectLogin::start.
	void chosen(const QString &id);

protected:
	void changeEvent(QEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	void ask();
	void setTiles(const QStringList &ids);
	// Apple's and GitHub's marks in the dock's text colour, again when the
	// theme changes.
	void drawMarks();

	Api *api;
	QList<QToolButton *> tiles;
	QColor ink;
	std::optional<QStringList> offered;
	bool waiting = false, wanted = true, asking = false;
};
