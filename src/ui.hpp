#pragma once

#include "workspace.hpp"

#include <QDateTime>
#include <QHash>
#include <QImage>

// The dock's visual system: VocalStack's tokens (from the web app's
// ds.css) for OBS's dark and light themes, one stylesheet that styles
// widgets by their `role` property, and the few components the dock is
// built from.

#include <QAbstractButton>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QStringList>
#include <QVariant>

#include <functional>

class QAbstractButton;
class QBoxLayout;
class QButtonGroup;
class QMenu;
class QPainter;
class QToolButton;
class QVariantAnimation;
class QVBoxLayout;

namespace ui {

struct Theme {
	bool dark = true;
	QString brand, primary, primaryHover, primaryText, muted, warn, error, live, ok;
	// The same colours as "r,g,b" for rgba() with an alpha.
	QString brandRgb, warnRgb, errorRgb, liveRgb, fgRgb;
	// A field's fill (the text colour at 5 % on the window) made opaque:
	// for the lists that open from a field.
	QString popup;

	static Theme of(const QWidget *w);
	QString stylesheet() const;
};

// Spinner frames, a check, the gaps of the 4 px grid.
extern const QStringList SPINNER;
constexpr int GAP_LABEL = 4, GAP_FIELD = 16, GAP_SECTION = 20, MARGIN = 12;
// Every pill on a page (lists, the language chips, buttons, Start) is
// this tall, as Auto detect / Custom is in OBS's default theme; the
// stylesheet pins it, OBS's theme's margins and heights aside.
constexpr int CONTROL_H = 40;

// Restyle `w` after a property it is styled by changed.
void repolish(QWidget *w);
// `font` at `by` times its size, whether that is given in points or (as a
// theme may) in pixels.
void scaleFont(QFont &font, qreal by);
void setRole(QWidget *w, const char *role);

// A small upper-case section label ("BROADCAST").
// A name something stands right after: no wider than its words on one line, and
// on two in a dock too narrow for that.
void hugName(QLabel *name);
QLabel *eyebrow(const QString &text, QWidget *parent = nullptr);
// Helper text, muted.
QLabel *muted(const QString &text = QString(), QWidget *parent = nullptr);
// A page title (1.15×, semibold).
QLabel *title(const QString &text, QWidget *parent = nullptr);
// A label and its control (and a note), stacked: one block of a page, to
// show or hide as one.
QWidget *field(QVBoxLayout *into, const QString &label, QWidget *control, QWidget *note = nullptr);
// A hairline across the page.
QFrame *rule(QWidget *parent = nullptr);
// A secondary action drawn as brand-coloured text ("muted": grey text).
QToolButton *linkButton(const QString &text, QWidget *parent = nullptr, const char *tone = nullptr);
// A button's words as wide as the button measures them itself (its size
// hint is that, and its padding and border), and the rest of its hint.
// That rest is the same whatever the button says now: what a button is made
// to say by the room it has must never depend on what it says already, or
// two wordings can each ask for the other without end.
int wordsWidth(const QAbstractButton *button, const QString &words);
int chromeWidth(const QAbstractButton *button);
// A link that says the first of `forms` (the longest first) that fits the
// width of `within`, the widget it is a row of, so it never makes a narrow
// dock's page wider. Named for a screen reader by its longest form.
void fitLink(QToolButton *link, const QStringList &forms, QWidget *within);
// The lists that open from `root`'s combo boxes drawn as the stylesheet
// says: rounded (a translucent popup window), rows as pills, separators as
// hairlines. Once per combo box; again is harmless.
void polishFields(QWidget *root);
// A line icon in `ink`, `px` square: a pencil ("edit"), a plus ("add"), a
// gear ("gear"), two arrows passing ("switch"), one going round ("retry"), an arrow out of a box
// ("open") or out of a door ("signout").
QIcon lineIcon(const QString &kind, const QColor &ink, int px, qreal dpr);
// The same icon for a row of a styleMenu menu in `w`'s theme: muted as it
// rests, in the row's text colour when highlighted, faint when disabled.
QIcon menuIcon(const QString &kind, const QWidget *w, int px = 16);
// A menu drawn as the dock's lists are: rounded on a translucent window,
// rows as pills, in the theme `w` is in. Labels in a QWidgetAction are
// styled by their role, as on the page.
void styleMenu(QMenu *menu, const QWidget *w);
// The language lists (spoken, CC, subtitles) alike: each row with its flag
// (from /v1/languages, by the code in the item's data; `extra` for codes
// with none, such as Auto detect's ""; else a blank of the same size, so
// the names line up), and the list as wide as its longest name.
void setLanguageFlags(QComboBox *box, const QHash<QString, QString> &flags,
		      const QHash<QString, QString> &extra = {});
// A list row's item data for multiple choice: CheckedRole set (true or
// false) makes the row a choice that is ticked or not (a ✓ at its right);
// SectionRole true makes a disabled row a small heading over the rows
// under it.
constexpr int CheckedRole = Qt::UserRole + 2, SectionRole = Qt::UserRole + 3;
// Buttons take focus from the keyboard only, so a click leaves no ring.
void tabFocusOnly(QWidget *root);
// The button says `text` for a moment (✓ Copied), then what it said.
void flash(QAbstractButton *button, const QString &text, int ms = 1500);

// Two or three choices as pills, one of them on (the dashboard's switch):
// side by side where the frame has room for every option's words, else one
// option per line, so none is cut in a narrow dock.
class Segmented : public QFrame {
	Q_OBJECT

public:
	explicit Segmented(QWidget *parent = nullptr);
	// Less room around each option's words, where three must fit a narrow
	// panel. Before the options are added.
	void setDense(bool on);
	void addOption(const QString &label, const QVariant &value, const QString &tip = QString());
	QVariant value() const;
	void setValue(const QVariant &value);
	// That option's button; null for none.
	QWidget *option(const QVariant &value) const;
	// Said in a bubble when an option is clicked while the choice is greyed
	// out, and on hover then.
	void setWhyDisabled(const QString &text) { whyDisabled = text; }
	// As narrow as its widest option alone.
	QSize minimumSizeHint() const override;

signals:
	void changed(const QVariant &value);

protected:
	void resizeEvent(QResizeEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	void fit();
	QButtonGroup *group;
	QString whyDisabled;
	QPointer<QWidget> bubble;
};

// A note on a tinted background: tone "info", "warn" or "error"; ✕ when
// it can be dismissed. Rich text; links are signalled, not opened.
class Callout : public QFrame {
	Q_OBJECT

public:
	explicit Callout(QWidget *parent = nullptr);
	void setTone(const char *tone);
	void setText(const QString &html);
	// A bold title over a line of body text (plain text, either may be
	// empty), each wrapped balanced (balance_lines) at the width the
	// callout has, again whenever it changes.
	void setBalancedText(const QString &title, const QString &body);
	void setDismissible(bool on);
	// A row under the text (an Update now button).
	void addAction(QWidget *w);

signals:
	void dismissed();
	void linkActivated(const QString &link);

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	void rebalance();
	QString title, body;
	bool balanced = false;
	QLabel *text;
	QToolButton *close;
	QWidget *actions;
};

// An on/off switch (a sliding pill), for settings.
class Switch : public QAbstractButton {
	Q_OBJECT

public:
	explicit Switch(QWidget *parent = nullptr);
	QSize sizeHint() const override;

protected:
	void paintEvent(QPaintEvent *event) override;
};

// A fold's handle, as one of a page's rows: its name on the left where the
// rows' names start, a chevron in a round button where their controls end
// (down folded, a half turn to up open) and, folded, what is inside summed up
// beside it. Checked is open. Space or Enter opens and closes it.
class Disclosure : public QAbstractButton {
	Q_OBJECT

public:
	explicit Disclosure(const QString &text, QWidget *parent = nullptr);
	// Shown while folded, muted, elided to fit.
	void setSummary(const QString &text);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;

private:
	QString summary;
	bool hovered = false;
	qreal turn = 0; // the chevron: 0 folded, 1 open
	QVariantAnimation *spin;
};

// A small round (i) beside a heading, named for what it opens ("How
// captions work"): that is the page's, on clicked (or Space/Enter).
class InfoButton : public QAbstractButton {
	Q_OBJECT

public:
	explicit InfoButton(const QString &name, QWidget *parent = nullptr);
	QSize sizeHint() const override;

protected:
	void paintEvent(QPaintEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;

private:
	bool hovered = false;
};

// `html` in a bubble over the page, under `at` (in `of`'s own coordinates),
// until a click elsewhere or Esc; `followed` gets a link clicked in it.
QWidget *say_beside(QWidget *of, const QRect &at, const QString &html, const std::function<void(const QString &)> &followed = {});

// A mark at the end of a row's options, when there is something to say about
// the row: a ring with an i, or in the warning colour a disc with an
// exclamation mark. What it says shows on hover, and in a bubble beside the
// mark on a click (Space, Enter) or when the page asks (say). The row keeps
// the mark's place while it is not there, and the bubble lies over the page:
// nothing on the page ever moves for either.
class NoteMark : public QAbstractButton {
	Q_OBJECT

public:
	explicit NoteMark(QWidget *parent = nullptr);
	// `html`: its links are linkActivated's. Empty: nothing to say, no mark.
	void setNote(const QString &html, bool warn);
	void say();
	QSize sizeHint() const override;

signals:
	void linkActivated(const QString &link);

protected:
	void paintEvent(QPaintEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	QString note;
	bool warning = false, hovered = false;
	QPointer<QWidget> bubble;
};

// A card: a rounded panel holding rows, with hairlines between them.
class Card : public QFrame {
	Q_OBJECT

public:
	explicit Card(QWidget *parent = nullptr);
	// A row; a hairline goes above every row but the first.
	void addRow(QWidget *row);
	void addLayoutRow(QLayout *row);

private:
	QVBoxLayout *rows;
	int count = 0;
};

// A script to follow, as the dashboard lists them: a date badge (month over
// day; a dash when it has no time), the words' first line in italics, and
// "SCRIPT · N words" under it. One row of a choice: selected shows a ring.
class ScriptRow : public QFrame {
	Q_OBJECT

public:
	// `when` invalid: no time set. An empty `preview`: the "No script" row.
	ScriptRow(const QDateTime &when, const QString &preview, const QString &detail, QWidget *parent = nullptr);
	void setSelected(bool on);

signals:
	void clicked();

protected:
	void mousePressEvent(QMouseEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
};

// A workspace's mark, as the dashboard draws it: its own icon in a rounded
// square, a person for the personal workspace, else its initials on a tile
// of its colour.
class WorkspaceMark : public QWidget {
	Q_OBJECT

public:
	explicit WorkspaceMark(int side, QWidget *parent = nullptr);
	// `icon` null: the workspace has no icon of its own (or not yet).
	void setWorkspace(const Workspace &workspace, const QImage &icon);
	QSize sizeHint() const override { return QSize(side, side); }

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	Workspace workspace;
	QImage icon;
	int side;
};

// The mark alone, drawn in `box` (WorkspaceMark's, and the header's).
void paintWorkspaceMark(QPainter &p, const QRectF &box, const Workspace &workspace, const QImage &icon,
			const QWidget *on);

// The header's workspace: its mark in a soft ring, its name and a chevron,
// as a quiet pill that a menu opens from. Given less room the name is
// elided, then left out (the mark and the chevron stay, and the tooltip
// names it). Busy: the chevron turns into a spinner.
class WorkspaceButton : public QAbstractButton {
	Q_OBJECT

public:
	explicit WorkspaceButton(QWidget *parent = nullptr);
	// `label`: the name to show ("Personal workspace"); empty: its name.
	void setWorkspace(const Workspace &workspace, const QImage &icon, const QString &label = QString());
	void setBusy(bool on);
	// While its menu is open: drawn pressed, the chevron turned up.
	void setOpen(bool on);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;

private:
	Workspace workspace;
	QImage icon;
	QString label;
	bool hovered = false, open = false;
	QVariantAnimation *spinner;
	qreal spin = 0;
};

// A saved workspace as a row of the workspace menu: its mark, its name, its
// plan, and a tick by the one in use. The others show a ✕ on hover (or
// take Delete) to remove them; a click switches to it. Highlighted as the
// menu's rows are.
class WorkspaceRow : public QAbstractButton {
	Q_OBJECT

public:
	WorkspaceRow(const Workspace &workspace, const QImage &icon, const QString &label, const QString &plan,
		     bool current, QWidget *parent = nullptr);
	// False while switching cannot happen (transcribing): greyed, a click
	// does nothing; the ✕ still works.
	void setSwitchable(bool on);
	QSize sizeHint() const override;

signals:
	void forgetRequested();

protected:
	void paintEvent(QPaintEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	bool event(QEvent *event) override;

private:
	QRectF forgetRect() const;
	Workspace workspace;
	QImage icon;
	QString label, plan;
	bool current, switchable = true, hovered = false, overForget = false, pressedForget = false;
};

// A round button holding a line icon (lineIcon's kinds): quiet at rest, a
// soft disc on hover, tinted while checked. A badge is a dot at its corner
// (something new behind it). The gear turns a tooth's width on hover.
class IconButton : public QAbstractButton {
	Q_OBJECT

public:
	IconButton(const QString &kind, const QString &name, QWidget *parent = nullptr);
	void setBadge(bool on);
	bool badge() const { return badged; }
	QSize sizeHint() const override { return QSize(28, 28); }

protected:
	void paintEvent(QPaintEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;

private:
	QString kind;
	bool hovered = false, badged = false;
	QVariantAnimation *turn;
	qreal angle = 0;
};

// A button that says its words in full where it is wide enough for them,
// else the next shorter of the forms it was given ("Open transcript ↗",
// "Open ↗"). At least as wide as its shortest form; no wider by itself
// than its longest.
class FitButton : public QPushButton {
	Q_OBJECT

public:
	explicit FitButton(const QStringList &forms, QWidget *parent = nullptr);
	// The longest first. Its accessible name is the longest.
	void setForms(const QStringList &forms);
	const QStringList &words() const { return forms; }
	// Again, after something else set its words for a moment (flash).
	void fit();
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void resizeEvent(QResizeEvent *event) override;
	void changeEvent(QEvent *event) override;

private:
	// What it takes besides its words: its padding and border.
	int chrome() const;
	QStringList forms;
};

// Parts side by side where the row has room for them, else one over the
// other, so a narrow dock cuts none. They are added to box(), as to any
// row.
class FoldingRow : public QWidget {
	Q_OBJECT

public:
	explicit FoldingRow(QWidget *parent = nullptr);
	QBoxLayout *box() const { return row; }
	// Side by side, `part` (a widget or a layout of the row) is to have at
	// least `width`, or with HINT what its size hint asks: with less than
	// that for it, the row folds.
	static constexpr int HINT = -1;
	void setRoom(QObject *part, int width);
	// Folded, `part` stands at this side of its line (as wide as the row
	// otherwise).
	void setFoldedSide(QWidget *part, Qt::Alignment side);
	bool folded() const;
	QSize minimumSizeHint() const override;

protected:
	void resizeEvent(QResizeEvent *event) override;
	bool event(QEvent *event) override;

private:
	void fit();
	QBoxLayout *row;
	QHash<QObject *, int> rooms;
	QHash<QWidget *, Qt::Alignment> sides, unfolded;
};

// A setting as a row: its name and a note on the left, its control on the
// right (under them in a dock too narrow for both).
FoldingRow *settingRow(const QString &name, const QString &note, QWidget *control);

// A row's name and what stands at its right end (a switch, a swatch): on
// one line, CONTROL_H high, where both fit; in a narrower dock the name
// (wrapped, if it must be) over the rest, so nothing is cut. Which of the
// two depends on the width alone: what is hidden keeps its room, so showing
// or hiding it never changes the row's height.
class NameLine : public QWidget {
	Q_OBJECT

public:
	explicit NameLine(const QString &name, QWidget *parent = nullptr);
	QLabel *name() const { return label; }
	// At the right end, in the order added.
	void add(QWidget *w);
	// Where they stand on a line of their own: at the left (words, read
	// after the name; the default) or at the right (a control, under where
	// the other rows' are).
	void setLowerAlignment(Qt::Alignment side);
	// What is at the right end stays there, on the name's first line, in a
	// narrow dock too, and the name wraps beside it: a row's switch, at the
	// same place in every row.
	void setEndStays(bool on);
	// A picture before the name (with setEndStays), in the name's colour and
	// as large as its letters ask: drawn in the square it is given. In a dock
	// so narrow that the name needs the room, no row has one.
	using Picture = std::function<void(QPainter &, const QRectF &, const QColor &)>;
	void setPicture(const Picture &draw);
	bool pictured() const { return pictureRoom(width()) > 0; }
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override;
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	bool event(QEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	int pictureSize() const;
	// What the picture and its gap take of a row `width` wide; 0: none there.
	int pictureRoom(int width) const;
	// The height the row takes in `width`; `move` puts its parts there.
	int place(int width, bool move) const;
	int nameWidth() const;
	int endWidth() const;
	QLabel *label;
	QList<QWidget *> end;
	Qt::Alignment lower = Qt::AlignLeft;
	bool endStays = false;
	Picture picture;
};

// A row's options, under its name: a chip at the left, as wide as its words
// ask, and what else there is (links) at the right end of its line; in a
// dock too narrow for both, those under the chip, still at the right.
// Which of the two depends on the width alone, never on what shows, and
// neither does the chip's width: it leaves the right end its room whether or
// not anything is there.
class OptionsLine : public QWidget {
	Q_OBJECT

public:
	explicit OptionsLine(QWidget *chip, QWidget *parent = nullptr);
	// At the right end, in the order added.
	void add(QWidget *w);
	// The room the right end is counted as taking when the line is fitted
	// (what it holds at its widest): by default what is there now asks.
	void setEndRoom(int width);
	// The right end is on a line of its own, as wide as the row.
	bool folded() const { return twoLines; }
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override;
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void resizeEvent(QResizeEvent *event) override;
	bool event(QEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	int place(int width, bool move) const;
	QWidget *chip;
	QList<QWidget *> end;
	int endRoom = 0;
	mutable bool twoLines = false;
};

// One line of text that elides in its middle to fit (a long link).
class ElidedLabel : public QLabel {
	Q_OBJECT

public:
	explicit ElidedLabel(QWidget *parent = nullptr);
	void setFullText(const QString &text);
	QString fullText() const { return full; }
	void setElideMode(Qt::TextElideMode m) { mode = m; refit(); }
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void resizeEvent(QResizeEvent *event) override;

private:
	void refit();
	QString full;
	Qt::TextElideMode mode = Qt::ElideMiddle;
};

// A combo box that says when its list is about to open (to reload it).
class ReloadingCombo : public QComboBox {
	Q_OBJECT

public:
	using QComboBox::QComboBox;
	void showPopup() override;

signals:
	void aboutToShowPopup();
};

// A language as a pill: a mark (the translate mark), the
// language's flag (a globe for Auto detect) and its code, or what
// setSentence says in full, and a chevron; the list of languages, or a
// picker, opens from it.
class LanguageChip : public ReloadingCombo {
	Q_OBJECT

public:
	explicit LanguageChip(QWidget *parent = nullptr);
	// Flags by language code, from /v1/languages.
	void setFlags(const QHash<QString, QString> &flags);
	// The mark at the start: 文A for the spoken language, CC for captions.
	void setMark(const QString &m);
	// An item with this data shows it in place of a flag and code ("Off").
	static constexpr int TextRole = Qt::UserRole + 1;
	// Several chosen: the current item is the first, and "+n" the others.
	void setMore(int n);
	// Said in full in place of a flag and code, over the chip's whole
	// width: "🇪🇪 Estonian", then a quiet `tail` when there is room.
	struct Sentence {
		QString flag, name, tail;
		// A word before them in the regular weight ("Translate"), which
		// gives way first in a chip too narrow for both.
		QString lead;
		// The chip is as wide as its words ask, not as its row.
		bool hug = false;
		// Several languages (flag, name) in place of `name`: as many as
		// fit, then "+n".
		QList<QPair<QString, QString>> several;
		// The badge: in colour while something goes there, else grey;
		// solid, or an outline. No badge: the mark plain, as a chip
		// without a sentence has it (a choice that is never off).
		bool lit = true, outline = false, badge = true;
		// The tail in the warning colour (a problem with the choice).
		bool warnTail = false;
		bool operator==(const Sentence &o) const
		{
			return flag == o.flag && name == o.name && tail == o.tail && lead == o.lead && hug == o.hug &&
			       several == o.several && lit == o.lit && outline == o.outline && badge == o.badge &&
			       warnTail == o.warnTail;
		}
	};
	// What it says, as given again and again (the scene is looked at every
	// second): laid out and painted again only when that is another.
	void setSentence(const Sentence &s);
	// A chip as wide as its words (Sentence::hug), given `room`: all it
	// says where that fits, else without the word before its value, else
	// the room.
	int hugWidth(int room) const;
	// What several languages need at the least to be told: the first one's
	// name whole and the "+n" for the rest; 0 for a single value.
	int severalWidth() const;
	// Rows with CheckedRole are ticked and unticked in place (click, Space)
	// and the list stays open; rowToggled says which. Other rows choose
	// and close, as usual.
	void setMultiSelect(bool on);
	// Something else to open in place of the list (a language picker): a
	// click, Space, Enter or an arrow key calls it, and the choice changes
	// only through it (no wheel, no type-ahead).
	void setOpener(const std::function<void()> &open);
	void showPopup() override;
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	void rowToggled(int row);

protected:
	void paintEvent(QPaintEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void wheelEvent(QWheelEvent *event) override;

private:
	std::function<void()> opener;
	QString flagText() const;
	QString codeText() const;
	QString moreText() const { return more > 0 ? QStringLiteral("+%1").arg(more) : QString(); }
	QHash<QString, QString> flags;
	QString mark;
	Sentence sentence;
	void paintSentence(QPainter &p, const QColor &fg, int x, int end);
	void paintSeveral(QPainter &p, const QColor &fg, int x, int end);
	// What the sentence's value takes drawn in full, and the whole chip with
	// it (with or without the word before it).
	int valueWidth() const;
	int sentenceWidth(bool withLead) const;
	// Its value alone, whole: a language's name, or the first one's and the
	// "+n" for the rest, without flags.
	int nameWidth() const;
	bool hovered = false;
	bool multi = false;
	int more = 0;
};

} // namespace ui
