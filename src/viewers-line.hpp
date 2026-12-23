#pragma once

#include "viewers-get.hpp"

#include <QWidget>

class QLabel;
class QToolButton;

// The line under Start (src/viewers-get.hpp), drawn: its fullest form that
// fits in two lines at the dock's width, else its shortest. Two lines high
// whatever it says and however wide the dock, so the row over it and what
// is under it never move when what viewers get changes. With no route on,
// the words that turn each one on are links. While captions run,
// Transcript ↗ stands in the bottom right corner, at the end of the second
// line whatever the words say, and they wrap clear of it.
class ViewersLine : public QWidget {
	Q_OBJECT

public:
	explicit ViewersLine(QWidget *parent = nullptr);
	// `transcript`: Transcript ↗ shows. Again after the theme changed: the
	// links are in its colour.
	void setLine(const ViewersGet &line, bool transcript);

signals:
	// A link of the line with no route on: "scene", "cc" or "link".
	void routeClicked(const QString &which);
	void transcriptClicked();

protected:
	void resizeEvent(QResizeEvent *event) override;
	void showEvent(QShowEvent *event) override;

private:
	void fit();
	void place();
	QString html(const ViewersGetForm &form) const;
	ViewersGet line;
	bool transcriptShown = false;
	// `probe`: `text`'s twin, never shown, to measure a form before it is.
	QLabel *text, *probe;
	// Where the second of the label's two lines ends, from the line's top.
	int linesBottom = 0;
	QToolButton *transcript;
};
