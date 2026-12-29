#pragma once

#include <QAbstractButton>
#include <QBasicTimer>
#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QList>
#include <QPointer>
#include <QString>
#include <QWidget>

class QToolButton;

class QBoxLayout;

namespace ui {

class ElidedLabel;
class LinkAudience;
class NoteMark;

// A link on one line: the address (middle elided, selectable), Copy and
// Open ↗. In a dock too narrow to say any of the address beside them, the
// address on its own line and the two under it.
class LinkLine : public QWidget {
	Q_OBJECT

public:
	explicit LinkLine(QWidget *parent = nullptr);
	void setUrl(const QString &url);
	QString url() const { return address; }
	QSize minimumSizeHint() const override;

protected:
	void resizeEvent(QResizeEvent *event) override;

private:
	// Narrower than this, it takes two lines.
	int foldsBelow() const;
	int buttonsWidth(const QString &words) const;
	QBoxLayout *row;
	ElidedLabel *label;
	QToolButton *copy, *open;
	QString address;
};

// Why this stream's links could not be made, for ui::NoteMark's bubble.
QString linkFailure(const QString &error);

// A round button that is one small picture: a clipboard, a plus, a tick, or a
// QR code with a plus or a tick at its corner. Quiet at rest, a soft disc on
// hover.
class GlyphButton : public QAbstractButton {
	Q_OBJECT

public:
	enum class Glyph { Copy, Plus, Tick, QrAdd, QrThere };
	explicit GlyphButton(Glyph glyph, QWidget *parent = nullptr);
	void setGlyph(Glyph glyph);
	Glyph glyph() const { return shown; }
	// Drawn as one that has nothing to do yet; a click still answers.
	void setFaint(bool faint);
	QSize sizeHint() const override { return QSize(28, 28); }

protected:
	void paintEvent(QPaintEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;

private:
	Glyph shown;
	bool hovered = false, faint = false;
};

// An address, shortened to the room it has so that its end (the part that is
// this link's own) stays: "share.vocalst…/makpd4kvjje4", then
// "…/makpd4kvjje4", then the code alone.
QString shortAddress(const QString &address, const QFontMetricsF &font, qreal room);

// A few words that are a link: an address, or Try again.
class LinkWords : public QAbstractButton {
	Q_OBJECT

public:
	explicit LinkWords(QWidget *parent = nullptr);
	// The words, in the page's letters or some a little smaller.
	void say(const QString &words, const QFont &letters);

protected:
	void paintEvent(QPaintEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;

private:
	QFont letters;
	bool hovered = false;
};

// The addresses viewers open, a line each: its picture, its name, the address
// (a click opens it) and a clipboard that copies it. Every line is always
// there and as tall, whatever is known: a link not made yet is the start of
// its address and a bar where its code will be, one that cannot be had is
// greyed, so nothing moves when one comes or goes. The names show where the
// widget is wide enough for all of them, else none does.
class LinkLines : public QWidget {
	Q_OBJECT

public:
	enum class Line { Broadcast, Transcript, Video };
	struct State {
		enum Is {
			Off,	// not turned on or chosen: a click asks for it (wanted); `why`, on hover
			None,	// not to be had: `why`, on hover and on a click
			NotYet, // no address yet; `canMake`: a plus makes it, else `why`
			Making,
			There,	// `url`
			Failed, // a mark that says `why`, and Try again
		} is = NotYet;
		QString url;
		QString why;
		bool canMake = false;
		bool locked = false; // opens with a password only
	};

	explicit LinkLines(const QList<Line> &lines, QWidget *parent = nullptr);
	void setState(Line line, const State &state);
	State state(Line line) const;
	// Where a link not made yet will be, for the start of its address.
	void setHost(Line line, const QString &host);
	// The line's address to the clipboard, and a tick in place of the
	// clipboard's picture for a moment.
	void copy(Line line);
	// Who has the broadcast's link open and its QR code, on its line before
	// the clipboard.
	void setAudience(LinkAudience *widget);
	// Why a line has no address, in a bubble under its button. Nothing where
	// it has one, or no reason is known.
	void say(Line line);
	bool namesShown() const { return named; }
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	// A line that is Off was clicked.
	void wanted(ui::LinkLines::Line line);
	// The plus, or Try again.
	void make(ui::LinkLines::Line line);

protected:
	bool event(QEvent *event) override;
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void changeEvent(QEvent *event) override;
	void timerEvent(QTimerEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;

private:
	struct Row {
		Line line;
		QString name, host;
		State state;
		LinkWords *words;
		GlyphButton *button;
		NoteMark *mark;
		bool copied = false;
	};
	Row *row(Line line);
	// What a line has for its address between where the addresses start and
	// its clipboard.
	int roomFor(Line line) const;
	LinkAudience *audience = nullptr;
	void show(Row &r);
	void place();
	QList<Row> rows;
	bool named = false;
	int wordsAt = 0; // where the addresses start
	QBasicTimer pulse, tick;
	QElapsedTimer pulsing;
	QPointer<QWidget> bubble;
};

// On the broadcast's line: how many have its link open (while that is known,
// in a dock with the room to say it), and its QR code for the scene.
class LinkAudience : public QWidget {
	Q_OBJECT

public:
	// The link's QR code as a source in the scene: to be added, or there.
	enum class Qr { None, Add, InScene };
	explicit LinkAudience(QWidget *parent = nullptr);
	// How many have the link open now (-1: not known, as before captions
	// run).
	void setViewers(int count);
	void setQr(Qr qr);
	// Add QR code to scene found no scene: said under the button for a moment.
	void sayNoScene();
	// Studio mode: the QR code goes on the Program scene, and its words
	// say so, as On video's switch does of the captions on hover. `onAir`:
	// OBS streams or records, so it is seen at once.
	void setProgram(bool studio, bool onAir);
	// The count left out, in a narrow dock.
	void setNarrow(bool narrow);
	// What it takes with the count; and without.
	int fullWidth() const;
	int leastWidth() const;
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override { return sizeHint(); }

signals:
	// Add QR code to scene, and with it there, Remove QR code from scene.
	void addQr();
	void removeQr();
	// Clicked with no broadcast chosen to have a QR code of.
	void wantsBroadcast();
	// It takes more or less room now.
	void asksRoom();

protected:
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void changeEvent(QEvent *event) override;

private:
	void showQr();
	QString count() const;
	int countWidth() const;
	GlyphButton *button;
	int viewers = -1;
	bool narrow = false;
	Qr qr = Qr::None;
	bool toProgram = false, onAir = false;
};

} // namespace ui
