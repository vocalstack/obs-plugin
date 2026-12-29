#pragma once

#include <QBasicTimer>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPair>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QWidget>

class QAbstractButton;
class QPainter;
class QRadioButton;

namespace ui {

// A flag in `box`, as large as the painter's font would have it: the emoji
// where the system's typeface has flags (macOS), else the picture of it the
// plugin carries (Windows has none, Linux not always).
void drawFlag(QPainter &p, const QRectF &box, const QString &emoji);
// Whether flags are drawn from the pictures: the system's own way until this
// is called (the dock test looks at both).
void setFlagPictures(bool on);
// Whether what moves by itself (the bars by Auto detect's wait, a link being
// made) stands still: as the system asks for less motion, until setStill is
// called (the dock test looks at both).
void setStill(bool on);
bool still();

// The spoken language, as one choice of two: One language (with a button that
// names it and asks for another) or Auto detect (which needs a moment, and
// takes any of them). Two halves in one outline, side by side where both have
// the room their words need, else one under the other; as high whichever is
// chosen. The halves are radio buttons to the keyboard and a screen reader,
// what each means as their descriptions.
class SpokenChoice : public QWidget {
	Q_OBJECT

public:
	// `name`: what is chosen ("Spoken language"), for a screen reader.
	explicit SpokenChoice(const QString &name, QWidget *parent = nullptr);
	// The languages it can be, (name, code), and their flags by code.
	void setLanguages(const QList<QPair<QString, QString>> &languages, const QHash<QString, QString> &flags);
	// The choice: a language's code, or empty for Auto detect (the language
	// One language stands for stays).
	void setValue(const QString &code);
	QString value() const;
	// One of the two pressed for the person: as a click on it.
	void choose(bool oneLanguage);
	// Whether Auto detect, chosen, says it needs a moment: not while captions
	// run and the language is known. Else, and while it is not chosen, it says
	// Multiple Languages there.
	void setWaits(bool on);
	bool waits() const { return waiting; }
	// The language One language stands for.
	void setLanguage(const QString &code);
	QString language() const { return lang; }
	// The button that names the language.
	QWidget *languageButton() const;
	// The words that show shortened at the width it has now, the language's
	// name aside (for the dock test).
	QStringList cut() const;

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override;

signals:
	// Chosen by hand: One language's code, or empty for Auto detect.
	void changed(const QString &code);
	// The button was pressed: another language is wanted.
	void languageAsked();

protected:
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void changeEvent(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void timerEvent(QTimerEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	// Where things are in one half, left to right, for a width of the whole.
	struct Plan {
		bool stacked = false;
		qreal scale = 1, pad = 0, gap = 0, col = 0;
		// The language's button: its flag's middle and size, where the name
		// starts and what follows it (the arrow), and how near the half's
		// edge it may come.
		struct {
			qreal flag = 0, px = 0, name = 0, after = 0, edge = 0;
		} button;
		// One half, where Auto detect's wait is said on one line; `grow`:
		// what its other lines add, to both halves side by side.
		QSizeF half;
		qreal grow = 0;
		qreal grown(int which) const { return stacked && which == 0 ? 0 : grow; }
		// The words' edge and room, from the half's left: nearer to the
		// outline where nothing stands beside them.
		qreal text() const { return pad + col + gap; }
		qreal room() const { return half.width() - text() - (stacked ? button.edge : pad); }
	};
	Plan plan(int width) const;
	QRectF halfAt(const Plan &at, int which) const;
	QRectF buttonAt(const Plan &at) const;
	QRectF barsAt(const Plan &at) const;
	void place();
	void paintHalf(QPainter &p, const Plan &at, int which);
	void rise();
	QFont wordsFont(qreal by, int weight) const;
	QFont fitted(QFont f, const QString &words, qreal room) const;
	QFont waitFont(const QString &says, qreal room) const;
	int underLines(qreal room) const;
	QString languageName() const;
	qreal commonNames() const;
	QString moreText() const;
	QStringList flagsShown() const;

	QRadioButton *one, *any;
	QAbstractButton *other;
	QList<QPair<QString, QString>> languages;
	QHash<QString, QString> flags;
	QString name, lang = QStringLiteral("en");
	bool waiting = true;
	// The bars by the wait, on their way up.
	QBasicTimer rising;
	QElapsedTimer risen;
};

} // namespace ui
