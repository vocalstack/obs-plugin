#include "language-picker.hpp"

#include "language-choice.hpp"
#include "language-grid.hpp"
#include "language-search.hpp"
#include "mirror.hpp"
#include "picker-style.hpp"
#include "ui.hpp"

#include <QCoreApplication>
#include <QDialog>
#include <QFontInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <cmath>

namespace ui {

// ---------------------------------------------------------------------------
// Every word the picker says itself (the title and the pinned choices come
// with the setup).
// ---------------------------------------------------------------------------

struct LanguagePickerCopy {
	Q_DECLARE_TR_FUNCTIONS(LanguagePicker)

public:
	QString search, close, notLoaded, noMatch, languages, chosen, noneChosen, clear, cancel, done;

	static LanguagePickerCopy get()
	{
		LanguagePickerCopy c;
		c.search = tr("Search languages");
		c.close = tr("Close");
		c.notLoaded = tr("Loading languages…");
		c.noMatch = tr("No language matches “%1”.");
		c.languages = tr("Languages");
		c.chosen = tr("%1 chosen");
		c.noneChosen = tr("None chosen");
		c.clear = tr("Clear");
		c.cancel = tr("Cancel");
		c.done = tr("Done");
		return c;
	}
};

namespace {

using namespace picker;

// A cell's padding: the grid sits this far out, so its text lines up with
// the title and the pinned row above it.
constexpr int CELL_PAD = 8;
// The focus ring's reach outside a pill (2 px out, 2 px wide).
constexpr int RING = 3;

// ---------------------------------------------------------------------------
// The pinned choices: pills in a row that wraps, the current one filled.
// ---------------------------------------------------------------------------

class PinnedRow : public QWidget {
public:
	PinnedRow(const Colors &colors, const QList<LanguagePickerOption> &list, QWidget *parent)
		: QWidget(parent),
		  c(colors),
		  pills(list)
	{
		setFocusPolicy(Qt::StrongFocus);
		setMouseTracking(true);
		setAttribute(Qt::WA_Hover);
		QSizePolicy sp(QSizePolicy::Expanding, QSizePolicy::Preferred);
		sp.setHeightForWidth(true);
		setSizePolicy(sp);
	}

	std::function<void(const QString &)> picked;
	// The current choice: the pill with it is filled (none: -1).
	int current = -1;

	void setPills(const QList<LanguagePickerOption> &list)
	{
		pills = list;
		hover = -1;
		focusAt = qBound(0, focusAt, qMax(0, int(pills.size()) - 1));
		updateGeometry();
		update();
	}

	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int w) const override { return layout(w).height; }
	QSize sizeHint() const override { return QSize(600, heightForWidth(600)); }
	QSize minimumSizeHint() const override { return QSize(120, PILL_H + 2 * RING); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		ui::Mirror mirror(p, this);
		const Layout l = layout(width());
		for (int i = 0; i < pills.size(); i++)
			paintPill(p, i, l.rects[i]);
	}
	void mouseMoveEvent(QMouseEvent *e) override
	{
		const int at = indexAt(e->position());
		if (at != hover) {
			hover = at;
			setCursor(at >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
			update();
		}
	}
	void leaveEvent(QEvent *) override
	{
		hover = -1;
		update();
	}
	void mousePressEvent(QMouseEvent *e) override
	{
		pressed = indexAt(e->position());
		QWidget::mousePressEvent(e);
	}
	void mouseReleaseEvent(QMouseEvent *e) override
	{
		const int at = indexAt(e->position());
		if (at >= 0 && at == pressed && e->button() == Qt::LeftButton && picked)
			picked(pills[at].code);
	}
	void keyPressEvent(QKeyEvent *e) override
	{
		if (pills.isEmpty())
			return QWidget::keyPressEvent(e);
		switch (e->key()) {
		case Qt::Key_Left:
			focusAt = (focusAt - 1 + int(pills.size())) % int(pills.size());
			update();
			return;
		case Qt::Key_Right:
			focusAt = (focusAt + 1) % int(pills.size());
			update();
			return;
		case Qt::Key_Space:
		case Qt::Key_Return:
		case Qt::Key_Enter:
			if (picked)
				picked(pills[focusAt].code);
			return;
		default:
			QWidget::keyPressEvent(e);
		}
	}
	void focusInEvent(QFocusEvent *e) override
	{
		if (current >= 0)
			focusAt = current;
		QWidget::focusInEvent(e);
		update();
	}
	void focusOutEvent(QFocusEvent *e) override
	{
		QWidget::focusOutEvent(e);
		update();
	}

private:
	static constexpr int PILL_H = 32, GAP = 8, PAD = 14;

	struct Layout {
		QList<QRectF> rects;
		int height = PILL_H;
	};

	QFont labelFont(bool strong) const
	{
		QFont f = font();
		f.setWeight(strong ? QFont::DemiBold : QFont::Normal);
		return f;
	}
	QFont flagFont() const
	{
		QFont f = font();
		f.setPixelSize(qRound(QFontInfo(font()).pixelSize() * 1.2));
		return f;
	}
	int pillWidth(int i) const
	{
		const LanguagePickerOption &pill = pills[i];
		int w = PAD;
		if (!pill.flag.isEmpty())
			w += QFontMetrics(flagFont()).horizontalAdvance(pill.flag) + 7;
		w += QFontMetrics(labelFont(true)).horizontalAdvance(pill.name);
		if (i == current)
			w += 8 + TICK;
		return w + PAD + 2;
	}
	static constexpr int TICK = 14;

	Layout layout(int width) const
	{
		// Inset by the focus ring's reach, so it is never cut at the edges.
		Layout l;
		const qreal left = RING, right = width - RING;
		qreal x = left, y = RING;
		for (int i = 0; i < pills.size(); i++) {
			const int w = qMin(pillWidth(i), int(right - left));
			if (x > left && x + w > right) {
				x = left;
				y += PILL_H + GAP;
			}
			l.rects << QRectF(x, y, w, PILL_H);
			x += w + GAP;
		}
		l.height = int(y) + PILL_H + RING;
		return l;
	}
	int indexAt(const QPointF &where) const
	{
		const QPointF pos = ui::unmirrored(this, where);
		const Layout l = layout(width());
		for (int i = 0; i < l.rects.size(); i++)
			if (l.rects[i].contains(pos))
				return i;
		return -1;
	}

	void paintPill(QPainter &p, int i, const QRectF &rr) const
	{
		const LanguagePickerOption &pill = pills[i];
		const QRectF r = rr.adjusted(0.5, 0.5, -0.5, -0.5);
		const bool on = i == current;
		const bool hot = hover == i && !on;
		const qreal radius = r.height() / 2;
		if (on) {
			p.setPen(Qt::NoPen);
			p.setBrush(c.primary);
		} else {
			p.setPen(QPen(alpha(c.fg, hot ? 52 : 30), 1));
			p.setBrush(alpha(c.fg, hot ? 20 : (c.dark ? 9 : 6)));
		}
		p.drawRoundedRect(r, radius, radius);
		if (hasFocus() && focusAt == i) {
			p.setPen(QPen(c.brand, 2));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(r.adjusted(-2, -2, 2, 2), radius + 2, radius + 2);
		}
		const QColor ink = on ? c.onPrimary : alpha(c.fg, 225);
		ui::Mirror mirror(p, this);
		qreal x = r.left() + PAD;
		if (!pill.flag.isEmpty()) {
			p.setFont(flagFont());
			const int fw = QFontMetrics(flagFont()).horizontalAdvance(pill.flag);
			p.setPen(ink);
			mirror.text(QRectF(x, r.top(), fw + 1, r.height()), Qt::AlignVCenter, pill.flag);
			x += fw + 7;
		}
		const QFont lf = labelFont(on);
		p.setFont(lf);
		p.setPen(ink);
		const qreal end = r.right() - PAD - (on ? 8 + TICK : 0);
		mirror.text(QRectF(x, r.top(), end - x, r.height()), Qt::AlignVCenter,
			    QFontMetrics(lf).elidedText(pill.name, Qt::ElideRight, int(end - x)));
		if (on)
			mirror.upright(QRectF(r.right() - PAD - TICK, r.center().y() - TICK / 2.0, TICK, TICK),
				       [&](const QRectF &at) { tick(p, at, c.onPrimary); });
	}

	Colors c;
	QList<LanguagePickerOption> pills;
	int hover = -1, pressed = -1, focusAt = 0;
};

// ---------------------------------------------------------------------------
// Every language, in columns read downwards, those the search finds in the
// same places from the first. Painted, not a hundred widgets.
// ---------------------------------------------------------------------------

class Grid : public QWidget {
public:
	Grid(const Colors &colors, const LanguagePickerCopy &copy, const QList<LanguagePickerOption> &list,
	     const QString &currentCode, bool hasCurrent, bool several, QWidget *parent)
		: QWidget(parent),
		  c(colors),
		  t(copy),
		  current(hasCurrent && !several ? currentCode : QString()),
		  marking(hasCurrent && !several && !currentCode.isEmpty()),
		  multi(several)
	{
		setFocusPolicy(Qt::StrongFocus);
		setMouseTracking(true);
		setAttribute(Qt::WA_Hover);
		setAccessibleName(copy.languages);
		takeItems(list);
		setFilter(QString());
	}

	// A new list (it arrived while the picker was open): the same filter
	// over it.
	void setItems(const QList<LanguagePickerOption> &list)
	{
		takeItems(list);
		setFilter(filter);
	}
	// Several at once: those ticked.
	void setChosen(const QStringList &codes)
	{
		chosen = codes;
		update();
	}

	std::function<void(const QString &)> picked;
	// Up from the top of the first column: back to the search.
	std::function<void()> leftTop;

	void setFit(const LanguageGridFit &f)
	{
		fit = f;
		setFixedHeight(items.isEmpty() ? EMPTY_H : fit.height());
		update();
	}
	// Not loaded (no connection when the dock started): a line to say so.
	static constexpr int EMPTY_H = 96;
	int count() const { return int(items.size()); }

	void setFilter(const QString &f)
	{
		filter = f.trimmed();
		shown = filter_languages(search, filter);
		focusAt = 0;
		// Unfiltered, the keys start on the current language.
		if (filter.isEmpty())
			for (int k = 0; k < shown.size(); k++)
				if (marking && items[shown[k]].code == current)
					focusAt = k;
		hover = -1;
		update();
	}
	// What Enter in the search takes: the first found that can be picked.
	bool pickFirst()
	{
		if (filter.isEmpty())
			return false;
		const int k = first_pickable(shown, disabled);
		if (k < 0)
			return false;
		pickAt(k);
		return true;
	}
	void focusFirst()
	{
		focusAt = 0;
		setFocus(Qt::TabFocusReason);
		update();
		reveal();
	}
	// The keys moved to a cell: its rectangle, to scroll it into view.
	std::function<void(const QRect &)> focusMoved;
	// The narrowest a cell can be with text of `px`: the widest flag and
	// name with the code (or the tick) after them, none of them cut.
	int neededWidth(int px) const
	{
		const QFontMetricsF name(pxFont(px, QFont::DemiBold)), flag(pxFont(px * 1.2)), code(pxFont(px * 0.8));
		qreal fixed = 2 * CELL_PAD + qRound(px * 0.45) + 10;
		if (multi)
			fixed += boxSize(px) + qRound(px * 0.6);
		qreal widest = 0;
		for (const LanguagePickerOption &it : items)
			widest = qMax(widest, flag.horizontalAdvance(it.flag) + name.horizontalAdvance(it.name) +
						      qMax(code.horizontalAdvance(it.code), qreal(qRound(px * 1.05))));
		return int(std::ceil(fixed + widest)) + 2;
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const int px = fit.fontPx > 0 ? fit.fontPx : 13;
		if (items.isEmpty()) {
			p.setPen(c.muted);
			p.setFont(pxFont(px));
			p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, t.notLoaded);
			return;
		}
		if (shown.isEmpty()) {
			p.setPen(c.muted);
			p.setFont(pxFont(px));
			const QString said = QFontMetrics(pxFont(px)).elidedText(t.noMatch.arg(filter), Qt::ElideMiddle, width() - 2 * CELL_PAD);
			p.drawText(QRectF(CELL_PAD, 0, width() - 2 * CELL_PAD, qMin(height(), EMPTY_H)), Qt::AlignCenter, said);
			return;
		}
		ui::Mirror mirror(p, this);
		for (int k = 0; k < shown.size(); k++)
			paintCell(p, k);
		// What Enter in the search takes: the first found, ringed.
		const int first = first_pickable(shown, disabled);
		if (!filter.isEmpty() && !hasFocus() && first >= 0) {
			const QRectF r = cellRect(first).adjusted(-0.5, -0.5, 0.5, 0.5);
			const qreal radius = qMin(8.0, r.height() * 0.3) + 0.5;
			p.setPen(QPen(alpha(c.brand, 200), 1.5));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(r, radius, radius);
		}
	}
	void mouseMoveEvent(QMouseEvent *e) override
	{
		const int at = indexAt(e->position());
		if (at != hover) {
			hover = at;
			setCursor(at >= 0 && pickable(at) ? Qt::PointingHandCursor : Qt::ArrowCursor);
			update();
		}
	}
	void leaveEvent(QEvent *) override
	{
		hover = -1;
		update();
	}
	void mousePressEvent(QMouseEvent *e) override
	{
		pressed = indexAt(e->position());
		QWidget::mousePressEvent(e);
	}
	void mouseReleaseEvent(QMouseEvent *e) override
	{
		const int at = indexAt(e->position());
		if (at >= 0 && at == pressed && e->button() == Qt::LeftButton) {
			focusAt = at;
			pickAt(at);
		}
	}
	bool event(QEvent *e) override
	{
		if (e->type() == QEvent::ToolTip) {
			const int at = indexAt(static_cast<QHelpEvent *>(e)->pos());
			const QString tip = at >= 0 ? items[shown[at]].tooltip : QString();
			if (tip.isEmpty())
				QToolTip::hideText();
			else
				QToolTip::showText(static_cast<QHelpEvent *>(e)->globalPos(), tip, this, cellRect(at).toRect());
			return true;
		}
		return QWidget::event(e);
	}
	void keyPressEvent(QKeyEvent *e) override
	{
		if (shown.isEmpty())
			return QWidget::keyPressEvent(e);
		const int rows = qMax(1, fit.rows);
		switch (e->key()) {
		case Qt::Key_Up:
			if (focusAt == 0 && leftTop)
				leftTop();
			else
				setFocusAt(focusAt - 1);
			return;
		case Qt::Key_Down:
			setFocusAt(focusAt + 1);
			return;
		case Qt::Key_Left:
			if (focusAt - rows >= 0)
				setFocusAt(focusAt - rows);
			return;
		case Qt::Key_Right:
			if (focusAt + rows < shown.size())
				setFocusAt(focusAt + rows);
			return;
		case Qt::Key_Space:
		case Qt::Key_Return:
		case Qt::Key_Enter:
			pickAt(focusAt);
			return;
		default:
			QWidget::keyPressEvent(e);
		}
	}
	void focusInEvent(QFocusEvent *e) override
	{
		QWidget::focusInEvent(e);
		update();
		reveal();
	}
	void focusOutEvent(QFocusEvent *e) override
	{
		QWidget::focusOutEvent(e);
		update();
	}

private:
	void setFocusAt(int k)
	{
		focusAt = qBound(0, k, int(shown.size()) - 1);
		update();
		reveal();
	}
	void reveal()
	{
		if (focusMoved && focusAt >= 0 && focusAt < shown.size())
			focusMoved(cellRect(focusAt).toAlignedRect());
	}
	void takeItems(const QList<LanguagePickerOption> &list)
	{
		items = list;
		search.clear();
		disabled.clear();
		for (const LanguagePickerOption &l : items) {
			search << LanguageSearchItem{l.name, l.code};
			disabled << l.disabled;
		}
	}
	bool pickable(int k) const { return k >= 0 && k < shown.size() && !items[shown[k]].disabled; }
	void pickAt(int k)
	{
		if (pickable(k) && picked)
			picked(items[shown[k]].code);
	}
	static qreal boxSize(qreal px) { return qRound(px * 1.15); }
	qreal columnWidth() const
	{
		const int cols = qMax(1, fit.columns);
		return (width() - (cols - 1) * GRID_GAP_X) / qreal(cols);
	}
	QRectF cellRect(int k) const
	{
		int col = 0, row = 0;
		grid_cell(fit, k, col, row);
		const qreal w = columnWidth();
		return QRectF(col * (w + GRID_GAP_X), row * (fit.rowHeight + fit.gapY), w, fit.rowHeight);
	}
	int indexAt(const QPointF &where) const
	{
		const QPointF pos = ui::unmirrored(this, where);
		for (int k = 0; k < shown.size(); k++)
			if (cellRect(k).contains(pos))
				return k;
		return -1;
	}

	void paintCell(QPainter &p, int k) const
	{
		const LanguagePickerOption &it = items[shown[k]];
		const QRectF r = cellRect(k).adjusted(0.5, 0.5, -0.5, -0.5);
		const bool off = it.disabled;
		const bool on = marking && it.code == current && !off;
		const bool ticked = multi && chosen.contains(it.code);
		const bool hot = hover == k && !off;
		const qreal px = fit.fontPx, radius = qMin(8.0, r.height() * 0.3);
		p.setPen(Qt::NoPen);
		if (on)
			p.setBrush(c.primary);
		else if (ticked)
			p.setBrush(alpha(c.primary, hot ? 70 : 46));
		else
			p.setBrush(hot ? alpha(c.fg, c.dark ? 16 : 12) : Qt::transparent);
		p.drawRoundedRect(r, radius, radius);
		if (hasFocus() && focusAt == k) {
			p.setPen(QPen(c.brand, 2));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(r.adjusted(-1, -1, 1, 1), radius + 1, radius + 1);
		}

		const QColor ink = on ? c.onPrimary : alpha(c.fg, off ? 95 : 225);
		ui::Mirror mirror(p, this);
		qreal x = r.left() + CELL_PAD;
		// Several at once: the checkbox first.
		if (multi) {
			const qreal s = boxSize(px);
			const QRectF box(x, r.center().y() - s / 2, s, s);
			const qreal br = qMax(3.0, s * 0.22);
			if (ticked) {
				p.setPen(Qt::NoPen);
				p.setBrush(c.primary);
				p.drawRoundedRect(box, br, br);
				mirror.upright(box, [&](const QRectF &at) { tick(p, at, c.onPrimary); });
			} else {
				p.setPen(QPen(alpha(c.fg, off ? 40 : hot ? 150 : 110), 1.3));
				p.setBrush(off ? alpha(c.fg, 8) : Qt::transparent);
				p.drawRoundedRect(box.adjusted(0.65, 0.65, -0.65, -0.65), br, br);
			}
			x += s + qRound(px * 0.6);
		}
		const QFont flagF = pxFont(px * 1.2);
		p.setFont(flagF);
		const int fw = QFontMetrics(flagF).horizontalAdvance(it.flag);
		p.setPen(ink);
		if (off)
			p.setOpacity(0.4);
		mirror.text(QRectF(x, r.top(), fw + 1, r.height()), Qt::AlignVCenter, it.flag);
		p.setOpacity(1.0);
		x += fw + qRound(px * 0.45);

		// The end: the tick on the current language, else its code, quiet.
		qreal end = r.right() - CELL_PAD;
		if (on) {
			const qreal s = qRound(px * 1.05);
			mirror.upright(QRectF(end - s, r.center().y() - s / 2, s, s), [&](const QRectF &at) { tick(p, at, c.onPrimary); });
			end -= s + 8;
		} else {
			const QFont f = pxFont(px * 0.8);
			const int w = QFontMetrics(f).horizontalAdvance(it.code);
			p.setFont(f);
			p.setPen(alpha(c.muted, off ? 110 : hot ? 255 : 200));
			mirror.text(QRectF(end - w, r.top(), w + 1, r.height()), Qt::AlignVCenter, it.code);
			end -= w + 8;
		}

		const QFont nameF = pxFont(px, on || ticked ? QFont::DemiBold : QFont::Normal);
		p.setFont(nameF);
		p.setPen(ink);
		mirror.text(QRectF(x, r.top(), end - x, r.height()), Qt::AlignVCenter,
			    QFontMetrics(nameF).elidedText(it.name, Qt::ElideRight, int(end - x)));
	}

	Colors c;
	LanguagePickerCopy t;
	QList<LanguagePickerOption> items;
	QList<LanguageSearchItem> search;
	QList<bool> disabled;
	QString current;
	bool marking = false;
	// Several at once, and those ticked.
	bool multi = false;
	QStringList chosen;
	LanguageGridFit fit;
	QString filter;
	// The items the search finds, by index, in order: what is laid out.
	QList<int> shown;
	int hover = -1, pressed = -1, focusAt = 0;
};

// ---------------------------------------------------------------------------
// The modal: a dimmed backdrop and a card; the title, the search and ✕ at
// the top, the pinned choices under them, every language under those.
// Several at once: "N chosen" by the title, Clear, Cancel and Done under
// the languages.
// ---------------------------------------------------------------------------

constexpr int PAD = 24, RADIUS = 18, MAX_W = 1320, EDGE = 32, GRID_TOP = 12, GRID_BOTTOM = 18;

class Picker : public QDialog {
public:
	Picker(QWidget *from, QWidget *over, const LanguagePickerSetup &setup,
	       const std::function<void(const QString &)> &done,
	       const std::function<void(const QStringList &)> &doneMulti = nullptr);
	void refresh(const LanguagePickerSetup &setup);

protected:
	void paintEvent(QPaintEvent *) override;
	void mousePressEvent(QMouseEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void showEvent(QShowEvent *e) override;
	bool eventFilter(QObject *o, QEvent *e) override;

private:
	void place();
	void pick(QString code);
	// Several at once: those ticked, shown and counted.
	void setChosen(const QStringList &codes);
	void finish();

	Colors c;
	LanguagePickerCopy t;
	std::function<void(const QString &)> onDone;
	std::function<void(const QStringList &)> onDoneMulti;
	bool multi = false;
	QStringList chosen;
	QPointer<QWidget> over;
	// The dock's window: the OBS window, or the dock itself when it floats.
	QPointer<QWidget> anchor;
	QList<LanguagePickerOption> pinnedOptions;
	QWidget *panel = nullptr, *header = nullptr, *pinnedWrap = nullptr, *footer = nullptr;
	QLabel *count = nullptr;
	PinnedRow *pinned = nullptr;
	Grid *grid = nullptr;
	QScrollArea *scroll = nullptr;
	QLineEdit *search = nullptr;
	int basePx = 13;
};

Picker::Picker(QWidget *fromWidget, QWidget *overWidget, const LanguagePickerSetup &setup,
	       const std::function<void(const QString &)> &done, const std::function<void(const QStringList &)> &doneMulti)
	: QDialog(overWidget, Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
	  c(Colors::of(fromWidget)),
	  t(LanguagePickerCopy::get()),
	  onDone(done),
	  onDoneMulti(doneMulti),
	  multi(setup.multi),
	  chosen(setup.chosen),
	  over(overWidget),
	  anchor(fromWidget->window()),
	  pinnedOptions(setup.pinned)
{
	QList<LanguagePickerOption> languages = setup.languages;
	for (LanguagePickerOption &l : languages)
		if (l.flag.isEmpty())
			l.flag = QStringLiteral("🏳");
	setObjectName("vsLangPicker");
	setAttribute(Qt::WA_TranslucentBackground);
	setAttribute(Qt::WA_DeleteOnClose);
	setModal(true);
	setWindowTitle(setup.title);
	setAccessibleName(setup.title);
	setPalette(fromWidget->palette());

	const Theme theme = Theme::of(fromWidget);
	setStyleSheet(theme.stylesheet() + QStringLiteral(R"(
#vsLangPicker { background: transparent; }
#vsLangPanel, #vsLangScroll, #vsLangScroll > QWidget > QWidget { background: transparent; border: none; }
#vsLangPicker QLabel { background: transparent; border: none; }
#vsLangPicker QLineEdit#vsLangSearch { height: 32px; min-height: 32px; max-height: 32px; border-radius: 16px; padding: 0 14px; }
#vsLangScroll QScrollBar:vertical { background: transparent; width: 8px; margin: 2px 0; border: none; }
#vsLangScroll QScrollBar::handle:vertical { background: %1; border-radius: 4px; min-height: 28px; }
#vsLangScroll QScrollBar::add-line, #vsLangScroll QScrollBar::sub-line { height: 0; border: none; background: none; }
#vsLangScroll QScrollBar::add-page, #vsLangScroll QScrollBar::sub-page { background: none; }
)")
				   .arg(rgba(c.fg, 50)));

	panel = new QWidget(this);
	panel->setObjectName("vsLangPanel");
	{
		auto *probe = new QLabel(panel);
		probe->ensurePolished();
		basePx = qMax(11, QFontInfo(probe->font()).pixelSize());
		delete probe;
	}
	const QFont base = pxFont(basePx);
	auto *pv = new QVBoxLayout(panel);
	pv->setContentsMargins(0, 0, 0, 0);
	pv->setSpacing(0);

	// The title; the search and ✕ at its end.
	header = new QWidget;
	auto *hh = new QHBoxLayout(header);
	hh->setContentsMargins(PAD, PAD - 4, PAD - 10, 14);
	hh->setSpacing(12);
	auto *heading = new QLabel(setup.title);
	// Sized by style sheet: OBS's theme's font size beats setFont().
	heading->setStyleSheet(QStringLiteral("color: %1; font-size: %2px; font-weight: 600;")
				       .arg(rgba(c.fg, 255), QString::number(qRound(basePx * 1.38))));
	hh->addWidget(heading, 0, Qt::AlignVCenter);
	if (multi) {
		count = new QLabel;
		count->setStyleSheet(QStringLiteral("color: %1; font-size: %2px;")
					     .arg(rgba(c.muted, 255), QString::number(basePx)));
		hh->addSpacing(2);
		hh->addWidget(count, 0, Qt::AlignVCenter);
	}
	hh->addStretch(1);
	search = new QLineEdit;
	search->setObjectName("vsLangSearch");
	search->setPlaceholderText(t.search);
	search->setAccessibleName(t.search);
	search->setClearButtonEnabled(true);
	search->setMinimumWidth(160);
	search->setMaximumWidth(300);
	search->setFont(base);
	search->installEventFilter(this);
	hh->addWidget(search, 1, Qt::AlignVCenter);
	auto *x = new CloseX(c, header);
	x->setAccessibleName(t.close);
	x->setToolTip(t.close);
	connect(x, &QAbstractButton::clicked, this, &QDialog::reject);
	hh->addWidget(x, 0, Qt::AlignVCenter);
	pv->addWidget(header);

	// The pinned choices.
	pinnedWrap = new QWidget;
	auto *pw = new QVBoxLayout(pinnedWrap);
	pw->setContentsMargins(PAD - RING, 0, PAD - RING, 6);
	pinned = new PinnedRow(c, setup.pinned, pinnedWrap);
	pinned->setFont(base);
	pinned->setAccessibleName(setup.title);
	if (setup.hasCurrent)
		for (int i = 0; i < setup.pinned.size(); i++)
			if (setup.pinned[i].code == setup.current) {
				pinned->current = i;
				break;
			}
	pinned->picked = [this](const QString &code) { pick(code); };
	pw->addWidget(pinned);
	pinnedWrap->setVisible(!multi && !setup.pinned.isEmpty());
	pv->addWidget(pinnedWrap);

	// Every language.
	grid = new Grid(c, t, languages, setup.current, setup.hasCurrent, multi, nullptr);
	grid->picked = [this](const QString &code) {
		if (multi)
			setChosen(toggle_chosen(chosen, code));
		else
			pick(code);
	};
	grid->leftTop = [this]() { search->setFocus(Qt::BacktabFocusReason); };
	grid->focusMoved = [this](const QRect &cell) {
		const QPoint at = grid->mapTo(scroll->widget(), cell.center());
		scroll->ensureVisible(at.x(), at.y(), cell.width() / 2 + CELL_PAD, cell.height() / 2 + GRID_TOP);
	};
	connect(search, &QLineEdit::textChanged, grid, [this](const QString &text) {
		grid->setFilter(text);
		scroll->verticalScrollBar()->setValue(0);
	});
	scroll = new QScrollArea;
	scroll->setObjectName("vsLangScroll");
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidgetResizable(true);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setFocusPolicy(Qt::NoFocus);
	scroll->viewport()->setAutoFillBackground(false);
	auto *gridBox = new QWidget;
	gridBox->setAutoFillBackground(false);
	auto *gb = new QVBoxLayout(gridBox);
	gb->setContentsMargins(PAD - CELL_PAD, GRID_TOP, PAD - CELL_PAD, GRID_BOTTOM);
	gb->addWidget(grid);
	gb->addStretch(1);
	scroll->setWidget(gridBox);
	pv->addWidget(scroll, 1);

	// Several at once: Clear on the left; Cancel and Done on the right.
	QToolButton *clear = nullptr;
	QPushButton *cancel = nullptr, *doneButton = nullptr;
	if (multi) {
		footer = new QWidget;
		auto *fh = new QHBoxLayout(footer);
		fh->setContentsMargins(PAD - 6, 14, PAD, PAD - 6);
		fh->setSpacing(10);
		clear = linkButton(t.clear);
		clear->setFont(base);
		connect(clear, &QToolButton::clicked, this, [this]() { setChosen(QStringList()); });
		fh->addWidget(clear, 0, Qt::AlignVCenter);
		fh->addStretch(1);
		cancel = new QPushButton(t.cancel);
		cancel->setProperty("role", "secondary");
		cancel->setMinimumWidth(110);
		cancel->setCursor(Qt::PointingHandCursor);
		cancel->setAutoDefault(false);
		connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
		fh->addWidget(cancel, 0, Qt::AlignVCenter);
		doneButton = new QPushButton(t.done);
		doneButton->setProperty("role", "primary");
		doneButton->setMinimumWidth(120);
		doneButton->setCursor(Qt::PointingHandCursor);
		doneButton->setAutoDefault(false);
		connect(doneButton, &QPushButton::clicked, this, [this]() { finish(); });
		fh->addWidget(doneButton, 0, Qt::AlignVCenter);
		pv->addWidget(footer);
		setChosen(chosen);
	}

	setTabOrder(search, pinned);
	setTabOrder(pinned, grid);
	if (multi) {
		setTabOrder(grid, clear);
		setTabOrder(clear, cancel);
		setTabOrder(cancel, doneButton);
		setTabOrder(doneButton, x);
	} else {
		setTabOrder(grid, x);
	}

	if (over)
		over->installEventFilter(this);
	if (anchor && anchor != over)
		anchor->installEventFilter(this);
	place();
}

// Flags filled in as the picker shows them.
static QList<LanguagePickerOption> flagged(QList<LanguagePickerOption> list)
{
	for (LanguagePickerOption &l : list)
		if (l.flag.isEmpty())
			l.flag = QStringLiteral("🏳");
	return list;
}

void Picker::refresh(const LanguagePickerSetup &setup)
{
	pinnedOptions = setup.pinned;
	pinned->setPills(setup.pinned);
	pinned->current = -1;
	if (setup.hasCurrent)
		for (int i = 0; i < setup.pinned.size(); i++)
			if (setup.pinned[i].code == setup.current) {
				pinned->current = i;
				break;
			}
	pinnedWrap->setVisible(!multi && !setup.pinned.isEmpty());
	grid->setItems(flagged(setup.languages));
	place();
}

void Picker::setChosen(const QStringList &codes)
{
	chosen = codes;
	grid->setChosen(chosen);
	const int n = chosen_count(chosen);
	if (count)
		count->setText(n ? t.chosen.arg(n) : t.noneChosen);
}

void Picker::finish()
{
	const auto done = onDoneMulti;
	const QStringList picked = chosen;
	accept();
	if (done)
		done(picked);
}

void Picker::pick(QString code)
{
	const auto done = onDone;
	accept();
	if (done)
		done(code);
}

void Picker::place()
{
	QWidget *host = over ? over->window() : nullptr;
	if (anchor && host && anchor != host) {
		// The dock floats (on another screen, maybe): over it, on its
		// screen, as big as the OBS window would be there.
		const QRect screen = anchor->screen()->availableGeometry();
		QRect r(QPoint(), host->geometry().size().boundedTo(screen.size()));
		r.moveCenter(anchor->geometry().center());
		r.moveLeft(qBound(screen.left(), r.left(), screen.right() - r.width() + 1));
		r.moveTop(qBound(screen.top(), r.top(), screen.bottom() - r.height() + 1));
		setGeometry(r);
	} else if (host) {
		setGeometry(host->geometry());
	}
	const int w = qMin(MAX_W, width() - 2 * EDGE);
	const int room = height() - 2 * 24;
	panel->resize(w, room);
	panel->layout()->activate();
	const int gridW = w - 2 * (PAD - CELL_PAD);
	auto tall = [w](QWidget *part) {
		if (part->isHidden())
			return 0;
		part->layout()->activate();
		const int hfw = part->hasHeightForWidth() ? part->heightForWidth(w) : -1;
		return hfw > 0 ? hfw : part->sizeHint().height();
	};
	const int fixed = tall(header) + tall(pinnedWrap) + (footer ? tall(footer) : 0) + GRID_TOP + GRID_BOTTOM;
	const int avail = qMax(80, room - fixed);
	// Laid out for every language, so the card keeps its size as the
	// search narrows them.
	const LanguageGridFit fit = fit_language_grid(grid->count(), gridW, avail, basePx, 10,
						      [this](int px) { return grid->neededWidth(px); });
	grid->setFit(fit);
	scroll->setVerticalScrollBarPolicy(fit.scrolls ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
	const int h = qMin(room, fixed + grid->height());
	panel->setGeometry((width() - w) / 2, (height() - h) / 2, w, h);
	update();
}

void Picker::showEvent(QShowEvent *e)
{
	QDialog::showEvent(e);
	place();
	search->setFocus(Qt::OtherFocusReason);
}

void Picker::resizeEvent(QResizeEvent *e)
{
	QDialog::resizeEvent(e);
	if (panel)
		place();
}

bool Picker::eventFilter(QObject *o, QEvent *e)
{
	if ((o == over || o == anchor) && (e->type() == QEvent::Move || e->type() == QEvent::Resize))
		place();
	if (o == search && e->type() == QEvent::KeyPress) {
		auto *ke = static_cast<QKeyEvent *>(e);
		// Type, Enter: the first found, taken (several at once: ticked or
		// unticked, and what was typed selected, to type over).
		if (multi && (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter)) {
			if (grid->pickFirst())
				search->selectAll();
			return true;
		}
		if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
			// None in the grid: a pinned choice that matches ("off",
			// "auto", a quick pick), which stay shown.
			if (!grid->pickFirst() && !search->text().trimmed().isEmpty())
				for (const LanguagePickerOption &o : pinnedOptions)
					if (language_matches(o.name, o.code, search->text())) {
						pick(o.code);
						break;
					}
			return true;
		}
		if (ke->key() == Qt::Key_Escape && !search->text().isEmpty()) {
			search->clear();
			return true;
		}
		if (ke->key() == Qt::Key_Down) {
			grid->focusFirst();
			return true;
		}
	}
	return QDialog::eventFilter(o, e);
}

void Picker::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF r = QRectF(panel->geometry());
	paintBackdrop(p, rect(), r, c, RADIUS);
	// A hairline over the languages.
	p.setPen(QPen(alpha(c.fg, c.dark ? 22 : 20), 1));
	const qreal top = r.top() + scroll->geometry().top();
	p.drawLine(QPointF(r.left() + PAD, top + 0.5), QPointF(r.right() - PAD, top + 0.5));
	// And one over the footer.
	if (footer) {
		const qreal bottom = r.top() + footer->geometry().top();
		p.drawLine(QPointF(r.left() + PAD, bottom + 0.5), QPointF(r.right() - PAD, bottom + 0.5));
	}
}

void Picker::mousePressEvent(QMouseEvent *e)
{
	if (!panel->geometry().contains(e->position().toPoint()))
		reject();
	else
		QDialog::mousePressEvent(e);
}

} // namespace

void refreshLanguagePicker(QDialog *picker, const LanguagePickerSetup &setup)
{
	if (auto *p = dynamic_cast<Picker *>(picker))
		p->refresh(setup);
}

QDialog *showLanguagePicker(QWidget *from, QWidget *over, const LanguagePickerSetup &setup,
			    const std::function<void(const QString &)> &done)
{
	LanguagePickerSetup single = setup;
	single.multi = false;
	auto *d = new Picker(from, over ? over : from->window(), single, done);
	d->show();
	d->raise();
	d->activateWindow();
	return d;
}

QDialog *showMultiLanguagePicker(QWidget *from, QWidget *over, const LanguagePickerSetup &setup,
				 const std::function<void(const QStringList &)> &done)
{
	LanguagePickerSetup several = setup;
	several.multi = true;
	auto *d = new Picker(from, over ? over : from->window(), several, nullptr, done);
	d->show();
	d->raise();
	d->activateWindow();
	return d;
}

} // namespace ui
