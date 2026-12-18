#include "cc-picker.hpp"

#include "captions-guide.hpp"
#include "cc608.hpp"
#include "language-grid.hpp"
#include "ui.hpp"

#include <QAbstractButton>
#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QEvent>
#include <QFontInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScreen>
#include <QScrollBar>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace ui {

// ---------------------------------------------------------------------------
// Every word the picker shows, in one place.
// ---------------------------------------------------------------------------

struct CcPickerCopy {
	Q_DECLARE_TR_FUNCTIONS(CcPicker)

public:
	QString title, intro, defaultLabel, defaultNote, off, asSpoken, tickHint;
	QString languages, chosen, noneChosen, search, linkOnly, someLetters, legendLetters, legendLink, legendCc, makeCc, ccTag, linkTag, ccTarget, linkTarget;
	QString cancel, done, close, notLoaded;
	QString viewersGet, streamPlayer, streamCaptions, madeAtStart, aBroadcast, newBroadcast, oneLanguage;

	static CcPickerCopy get()
	{
		CcPickerCopy c;
		c.title = tr("Caption languages");
		c.intro = tr("The CC button shows one language. On a link, viewers choose.");
		c.defaultLabel = tr("CC button");
		c.defaultNote = tr("One language");
		c.off = tr("Off");
		c.asSpoken = tr("As spoken");
		c.tickHint = tr("Or pick a language below.");
		c.languages = tr("Pick for");
		c.chosen = tr("%1 on the link");
		c.noneChosen = tr("None on the link");
		c.search = tr("Search languages");
		c.linkOnly = tr("link only");
		c.someLetters = tr("CC drops some of its letters.");
		c.legendLetters = tr("Some letters drop on CC");
		c.legendCc = tr("Can go on CC");
		c.legendLink = tr("Can't go on CC");
		c.makeCc = tr("Use for CC");
		c.ccTag = tr("CC");
		c.linkTag = tr("LINK");
		c.ccTarget = tr("CC button");
		c.linkTarget = tr("Link");
		c.cancel = tr("Cancel");
		c.done = tr("Done");
		c.close = tr("Close");
		c.notLoaded = tr("The languages haven't loaded yet. Close this and try again in a moment.");
		c.viewersGet = tr("Link to share");
		c.streamPlayer = tr("This stream's player link");
		c.streamCaptions = tr("This stream's captions link");
		c.madeAtStart = tr("made at start");
		c.aBroadcast = tr("A broadcast");
		c.newBroadcast = tr("New broadcast…");
		c.oneLanguage = tr("The CC button carries one language.");
		return c;
	}
};

namespace {

QColor alpha(QColor c, int a)
{
	c.setAlpha(a);
	return c;
}

QColor mix(const QColor &a, const QColor &b, qreal t)
{
	return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
				float(a.blueF() + (b.blueF() - a.blueF()) * t), 1.0f);
}

QString rgba(const QColor &c, int a)
{
	return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(a);
}

QFont pxFont(qreal px, QFont::Weight weight = QFont::Normal)
{
	QFont f = QApplication::font();
	f.setPixelSize(qMax(1, qRound(px)));
	f.setWeight(weight);
	return f;
}

// The modal's colours, as the captions guide has them.
struct Colors {
	bool dark = true;
	QColor fg, muted, panel, brand, primary, onPrimary, warn;

	static Colors of(const QWidget *w)
	{
		const Theme t = Theme::of(w);
		Colors c;
		c.dark = t.dark;
		const QColor win = w->palette().window().color();
		c.muted = QColor(t.muted);
		c.brand = QColor(t.brand);
		c.primary = QColor(t.primary);
		c.onPrimary = QColor(t.primaryText);
		c.warn = QColor(t.warn);
		c.fg = c.dark ? QColor(255, 255, 255) : QColor("#1b1e27");
		c.panel = c.dark ? mix(win, Qt::white, 0.06) : QColor("#ffffff");
		return c;
	}
};

// A tick in `box`, in `ink`.
void tick(QPainter &p, const QRectF &box, const QColor &ink)
{
	QPen pen(ink, qMax(1.4, box.width() / 8.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	const qreal w = box.width();
	const QPointF pts[3] = {box.topLeft() + QPointF(w * 0.24, w * 0.52), box.topLeft() + QPointF(w * 0.43, w * 0.70),
				box.topLeft() + QPointF(w * 0.77, w * 0.32)};
	p.drawPolyline(pts, 3);
}

class CloseX : public QAbstractButton {
public:
	CloseX(const Colors &colors, QWidget *parent) : QAbstractButton(parent), c(colors)
	{
		setFixedSize(30, 30);
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::TabFocus);
		setAttribute(Qt::WA_Hover);
	}

protected:
	bool event(QEvent *e) override
	{
		if (e->type() == QEvent::HoverEnter || e->type() == QEvent::HoverLeave)
			update();
		return QAbstractButton::event(e);
	}
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
		const bool hot = underMouse() || isDown();
		if (hasFocus()) {
			p.setPen(QPen(c.brand, 2));
			p.setBrush(alpha(c.fg, 16));
			p.drawEllipse(r);
		} else if (hot) {
			p.setPen(Qt::NoPen);
			p.setBrush(alpha(c.fg, isDown() ? 36 : 22));
			p.drawEllipse(r);
		}
		p.setPen(QPen(alpha(c.fg, hot || hasFocus() ? 230 : 160), 1.6, Qt::SolidLine, Qt::RoundCap));
		const QPointF m = r.center();
		const qreal d = 4.5;
		p.drawLine(m + QPointF(-d, -d), m + QPointF(d, d));
		p.drawLine(m + QPointF(d, -d), m + QPointF(-d, d));
	}

private:
	Colors c;
};

// A cell's padding: the grid sits this far out, so its boxes line up
// with the text above and the tags with Done below.
constexpr int CELL_PAD = 8;

struct Item {
	QString name, code, flag;
	CcSupport support = CcSupport::Full;
};

// ---------------------------------------------------------------------------
// The Default CC: Off, As spoken, then the languages ticked, as radio pills
// that wrap. Those CC can't show are there too, dashed and not choosable,
// so it is plain why they can't be the default.
// ---------------------------------------------------------------------------

class DefaultRow : public QWidget {
public:
	struct Pill {
		QString code, label, sub, flag;
		bool enabled = true;
		QString tip;
	};

	DefaultRow(const Colors &colors, const CcPickerCopy &copy, QWidget *parent)
		: QWidget(parent),
		  c(colors),
		  t(copy)
	{
		setFocusPolicy(Qt::StrongFocus);
		setMouseTracking(true);
		setAttribute(Qt::WA_Hover);
		QSizePolicy sp(QSizePolicy::Expanding, QSizePolicy::Preferred);
		sp.setHeightForWidth(true);
		setSizePolicy(sp);
	}

	std::function<void(const QString &)> chosen;

	void setPills(const QList<Pill> &p, const QString &current, bool hint)
	{
		pills = p;
		selected = current;
		showHint = hint;
		if (focusAt >= pills.size())
			focusAt = 0;
		updateGeometry();
		update();
	}

	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int w) const override { return layout(w).height; }
	QSize sizeHint() const override { return QSize(600, heightForWidth(600)); }
	QSize minimumSizeHint() const override { return QSize(200, PILL_H); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const Layout l = layout(width());
		for (int i = 0; i < pills.size(); i++)
			paintPill(p, pills[i], l.rects[i], i);
		if (showHint && !l.hint.isEmpty()) {
			p.setFont(font());
			p.setPen(c.muted);
			p.drawText(l.hint, Qt::AlignVCenter | Qt::AlignLeft, t.tickHint);
		}
	}
	void mouseMoveEvent(QMouseEvent *e) override
	{
		const int at = indexAt(e->position());
		if (at != hover) {
			hover = at;
			setCursor(at >= 0 && pills[at].enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
			update();
		}
	}
	void leaveEvent(QEvent *) override
	{
		hover = -1;
		update();
	}
	void mouseReleaseEvent(QMouseEvent *e) override
	{
		const int at = indexAt(e->position());
		if (at >= 0 && pills[at].enabled && chosen) {
			focusAt = at;
			chosen(pills[at].code);
		}
	}
	void keyPressEvent(QKeyEvent *e) override
	{
		if (pills.isEmpty())
			return QWidget::keyPressEvent(e);
		auto step = [this](int d) {
			for (int n = 0; n < pills.size(); n++) {
				focusAt = (focusAt + d + int(pills.size())) % int(pills.size());
				if (pills[focusAt].enabled)
					break;
			}
			update();
		};
		switch (e->key()) {
		case Qt::Key_Left:
			step(-1);
			return;
		case Qt::Key_Right:
			step(1);
			return;
		case Qt::Key_Space:
			if (pills[focusAt].enabled && chosen)
				chosen(pills[focusAt].code);
			return;
		default:
			QWidget::keyPressEvent(e);
		}
	}
	void focusInEvent(QFocusEvent *e) override
	{
		// On the chosen one.
		for (int i = 0; i < pills.size(); i++)
			if (pills[i].code == selected)
				focusAt = i;
		QWidget::focusInEvent(e);
		update();
	}
	void focusOutEvent(QFocusEvent *e) override
	{
		QWidget::focusOutEvent(e);
		update();
	}
	bool event(QEvent *e) override
	{
		if (e->type() == QEvent::ToolTip) {
			auto *he = static_cast<QHelpEvent *>(e);
			const int at = indexAt(he->pos());
			if (at >= 0 && !pills[at].tip.isEmpty())
				QToolTip::showText(he->globalPos(), pills[at].tip, this);
			else
				QToolTip::hideText();
			return true;
		}
		return QWidget::event(e);
	}

private:
	static constexpr int PILL_H = 30, GAP = 8, PAD = 12, DOT = 12;
	// The focus ring's reach outside a pill (2 px out, 2 px wide).
	static constexpr int RING = 3;

	struct Layout {
		QList<QRectF> rects;
		QRectF hint;
		int height = PILL_H;
	};

	int pillWidth(const Pill &pill) const
	{
		const QFontMetrics fm(font());
		int w = PAD + DOT + 7;
		if (!pill.flag.isEmpty())
			w += QFontMetrics(flagFont()).horizontalAdvance(pill.flag) + 5;
		w += QFontMetrics(labelFont(true)).horizontalAdvance(pill.label);
		if (!pill.sub.isEmpty())
			w += 5 + QFontMetrics(subFont()).horizontalAdvance(pill.sub);
		return w + PAD + 2;
	}
	QFont labelFont(bool strong) const
	{
		QFont f = font();
		f.setWeight(strong ? QFont::DemiBold : QFont::Normal);
		return f;
	}
	QFont subFont() const
	{
		QFont f = font();
		f.setPixelSize(qMax(9, qRound(QFontInfo(font()).pixelSize() * 0.88)));
		return f;
	}
	QFont flagFont() const
	{
		QFont f = font();
		f.setPixelSize(qRound(QFontInfo(font()).pixelSize() * 1.2));
		return f;
	}

	Layout layout(int width) const
	{
		// Inset by the focus ring's reach, so it is never cut at the edges.
		Layout l;
		const qreal left = RING, right = width - RING;
		qreal x = left, y = RING;
		for (const Pill &pill : pills) {
			const int w = qMin(pillWidth(pill), int(right - left));
			if (x > left && x + w > right) {
				x = left;
				y += PILL_H + GAP;
			}
			l.rects << QRectF(x, y, w, PILL_H);
			x += w + GAP;
		}
		if (showHint) {
			const int hw = QFontMetrics(font()).horizontalAdvance(t.tickHint) + 4;
			if (x > left && x + 6 + hw > right) {
				x = left;
				y += PILL_H + GAP;
			}
			l.hint = QRectF(x + 6, y, hw, PILL_H);
		}
		l.height = int(y) + PILL_H + RING;
		return l;
	}

	int indexAt(const QPointF &pos) const
	{
		const Layout l = layout(width());
		for (int i = 0; i < l.rects.size(); i++)
			if (l.rects[i].contains(pos))
				return i;
		return -1;
	}

	void paintPill(QPainter &p, const Pill &pill, const QRectF &rr, int i) const
	{
		const QRectF r = rr.adjusted(0.5, 0.5, -0.5, -0.5);
		const bool on = pill.code == selected;
		const bool hot = hover == i && pill.enabled && !on;
		const qreal radius = r.height() / 2;
		if (on) {
			p.setPen(Qt::NoPen);
			p.setBrush(c.primary);
		} else if (!pill.enabled) {
			QPen dash(alpha(c.fg, c.dark ? 60 : 70), 1, Qt::DashLine);
			dash.setDashPattern({3, 3});
			p.setPen(dash);
			p.setBrush(Qt::NoBrush);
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
		const QColor ink = on ? c.onPrimary : (pill.enabled ? alpha(c.fg, 225) : c.muted);
		qreal x = r.left() + PAD;
		const qreal cy = r.center().y();
		// The radio: a ring, filled when chosen.
		const QRectF dot(x, cy - DOT / 2.0, DOT, DOT);
		if (pill.enabled || on) {
			p.setPen(QPen(on ? c.onPrimary : alpha(c.fg, 120), 1.4));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(dot.adjusted(0.7, 0.7, -0.7, -0.7));
			if (on) {
				p.setPen(Qt::NoPen);
				p.setBrush(c.onPrimary);
				p.drawEllipse(dot.center(), 3, 3);
			}
		} else {
			// Not choosable: a slashed ring.
			p.setPen(QPen(alpha(c.fg, 70), 1.2));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(dot.adjusted(1, 1, -1, -1));
			p.drawLine(dot.topRight() + QPointF(-2.5, 2.5), dot.bottomLeft() + QPointF(2.5, -2.5));
		}
		x += DOT + 7;
		if (!pill.flag.isEmpty()) {
			p.setFont(flagFont());
			if (!pill.enabled && !on)
				p.setOpacity(0.55);
			const int fw = QFontMetrics(flagFont()).horizontalAdvance(pill.flag);
			p.setPen(ink);
			p.drawText(QRectF(x, r.top(), fw, r.height()), Qt::AlignVCenter, pill.flag);
			p.setOpacity(1);
			x += fw + 5;
		}
		const QFont lf = labelFont(on);
		p.setFont(lf);
		p.setPen(ink);
		const qreal room = r.right() - PAD - x;
		const QString label = QFontMetrics(lf).elidedText(pill.label, Qt::ElideRight, int(room));
		const int lw = QFontMetrics(lf).horizontalAdvance(label);
		p.drawText(QRectF(x, r.top(), lw + 1, r.height()), Qt::AlignVCenter, label);
		x += lw + 5;
		if (!pill.sub.isEmpty() && x < r.right() - PAD) {
			p.setFont(subFont());
			p.setPen(on ? alpha(c.onPrimary, 200) : c.muted);
			p.drawText(QRectF(x, r.top(), r.right() - PAD - x, r.height()), Qt::AlignVCenter,
				   QFontMetrics(subFont()).elidedText(pill.sub, Qt::ElideRight, int(r.right() - PAD - x)));
		}
	}

	Colors c;
	CcPickerCopy t;
	QList<Pill> pills;
	QString selected;
	bool showHint = false;
	int hover = -1, focusAt = 0;
};

// ---------------------------------------------------------------------------
// How viewers get the languages on a link: this stream's link or a
// broadcast, two halves of one pill, the chosen one filled as the Default
// CC's is. The broadcast's half opens a list of them.
// ---------------------------------------------------------------------------

class LinkChoice : public QWidget {
public:
	LinkChoice(const Colors &colors, QWidget *parent) : QWidget(parent), c(colors)
	{
		setFocusPolicy(Qt::StrongFocus);
		setMouseTracking(true);
		setAttribute(Qt::WA_Hover);
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	}

	// This stream's half: its words and the quieter ones after them. The
	// broadcast's: its link or name, else "A broadcast".
	struct Half {
		QString label, sub;
	};
	void set(const Half &stream, const Half &broadcast, bool broadcastOn)
	{
		halves[0] = stream;
		halves[1] = broadcast;
		on = broadcastOn ? 1 : 0;
		focusAt = on;
		updateGeometry();
		update();
	}

	std::function<void()> streamChosen;
	// The broadcast's half, clicked: where it is on screen, for the list.
	std::function<void(const QRect &)> broadcastAsked;

	static constexpr int PILL_H = 30, RING = 3;
	QSize sizeHint() const override { return QSize(int(halfWidth(0) + halfWidth(1)) + 2 * RING, PILL_H + 2 * RING); }
	QSize minimumSizeHint() const override { return sizeHint(); }
	// As wide as it gets: the broadcast's link at its longest. Where it
	// goes is decided by this, so picking one moves nothing.
	int widest() const
	{
		qreal w = halfWidth(0) + 2 * RING;
		w += PAD + DOT + 7 + LABEL_MAX + 8 + CHEVRON + PAD + 2;
		return int(std::ceil(w));
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const QRectF all = QRectF(RING, RING, halfWidth(0) + halfWidth(1), PILL_H).adjusted(0.5, 0.5, -0.5, -0.5);
		const qreal radius = all.height() / 2;
		p.setPen(QPen(alpha(c.fg, 30), 1));
		p.setBrush(alpha(c.fg, c.dark ? 9 : 6));
		p.drawRoundedRect(all, radius, radius);
		// The chosen half filled; the other lit under the pointer.
		for (int i = 0; i < 2; i++) {
			const QRectF r = halfRect(i);
			if (i == on) {
				p.setPen(Qt::NoPen);
				p.setBrush(c.primary);
				p.drawRoundedRect(r, radius, radius);
			} else if (hover == i) {
				p.setPen(Qt::NoPen);
				p.setBrush(alpha(c.fg, c.dark ? 14 : 10));
				p.drawRoundedRect(r.adjusted(2, 2, -2, -2), radius - 2, radius - 2);
			}
			if (hasFocus() && focusAt == i) {
				p.setPen(QPen(c.brand, 2));
				p.setBrush(Qt::NoBrush);
				p.drawRoundedRect(r.adjusted(-2, -2, 2, 2), radius + 2, radius + 2);
			}
			paintHalf(p, i, r);
		}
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
	void mouseReleaseEvent(QMouseEvent *e) override
	{
		const int at = indexAt(e->position());
		if (at >= 0 && e->button() == Qt::LeftButton)
			activate(at);
	}
	void keyPressEvent(QKeyEvent *e) override
	{
		switch (e->key()) {
		case Qt::Key_Left:
		case Qt::Key_Right:
			focusAt = 1 - focusAt;
			update();
			return;
		case Qt::Key_Space:
			activate(focusAt);
			return;
		default:
			QWidget::keyPressEvent(e);
		}
	}
	void focusInEvent(QFocusEvent *e) override
	{
		focusAt = on;
		QWidget::focusInEvent(e);
		update();
	}
	void focusOutEvent(QFocusEvent *e) override
	{
		QWidget::focusOutEvent(e);
		update();
	}

private:
	static constexpr int PAD = 12, DOT = 12, LABEL_MAX = 300;

	void activate(int i)
	{
		focusAt = i;
		if (i == 0 && streamChosen)
			streamChosen();
		else if (i == 1 && broadcastAsked)
			broadcastAsked(QRect(mapToGlobal(halfRect(1).topLeft().toPoint()), halfRect(1).size().toSize()));
	}
	QFont labelFont(bool strong) const
	{
		QFont f = font();
		f.setWeight(strong ? QFont::DemiBold : QFont::Normal);
		return f;
	}
	QFont subFont() const
	{
		QFont f = font();
		f.setPixelSize(qMax(9, qRound(QFontInfo(font()).pixelSize() * 0.88)));
		return f;
	}
	qreal labelWidth(int i) const
	{
		return qMin<qreal>(LABEL_MAX, QFontMetricsF(labelFont(true)).horizontalAdvance(halves[i].label));
	}
	// The radio, the words, the sub, and on the broadcast's half its ▾.
	qreal halfWidth(int i) const
	{
		qreal w = PAD + DOT + 7 + labelWidth(i);
		if (!halves[i].sub.isEmpty())
			w += 5 + QFontMetricsF(subFont()).horizontalAdvance(halves[i].sub);
		if (i == 1)
			w += 8 + CHEVRON;
		return std::ceil(w + PAD + 2);
	}
	static constexpr qreal CHEVRON = 8;
	QRectF halfRect(int i) const
	{
		const qreal x = RING + (i == 0 ? 0 : halfWidth(0));
		return QRectF(x, RING, halfWidth(i), PILL_H).adjusted(0.5, 0.5, -0.5, -0.5);
	}
	int indexAt(const QPointF &pos) const
	{
		for (int i = 0; i < 2; i++)
			if (halfRect(i).contains(pos))
				return i;
		return -1;
	}
	void paintHalf(QPainter &p, int i, const QRectF &r) const
	{
		const bool lit = i == on;
		const QColor ink = lit ? c.onPrimary : alpha(c.fg, 225);
		qreal x = r.left() + PAD;
		const qreal cy = r.center().y();
		const QRectF dot(x, cy - DOT / 2.0, DOT, DOT);
		p.setPen(QPen(lit ? c.onPrimary : alpha(c.fg, 120), 1.4));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(dot.adjusted(0.7, 0.7, -0.7, -0.7));
		if (lit) {
			p.setPen(Qt::NoPen);
			p.setBrush(c.onPrimary);
			p.drawEllipse(dot.center(), 3, 3);
		}
		x += DOT + 7;
		const QFont lf = labelFont(lit);
		const QString label = QFontMetrics(lf).elidedText(halves[i].label, Qt::ElideMiddle, int(labelWidth(i)) + 1);
		const qreal lw = QFontMetricsF(lf).horizontalAdvance(label);
		p.setFont(lf);
		p.setPen(ink);
		p.drawText(QRectF(x, r.top(), lw + 1, r.height()), Qt::AlignVCenter, label);
		x += lw + 5;
		if (!halves[i].sub.isEmpty()) {
			const qreal sw = QFontMetricsF(subFont()).horizontalAdvance(halves[i].sub);
			p.setFont(subFont());
			p.setPen(lit ? alpha(c.onPrimary, 200) : c.muted);
			p.drawText(QRectF(x, r.top(), sw + 1, r.height()), Qt::AlignVCenter, halves[i].sub);
		}
		if (i == 1) {
			// ▾, drawn: at the half's end, as a list's chevron.
			const qreal cx = r.right() - PAD - CHEVRON / 2;
			QPen pen(lit ? c.onPrimary : alpha(c.fg, 170), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
			p.setPen(pen);
			p.setBrush(Qt::NoBrush);
			const QPointF pts[3] = {{cx - CHEVRON / 2, cy - 2}, {cx, cy + 2.5}, {cx + CHEVRON / 2, cy - 2}};
			p.drawPolyline(pts, 3);
		}
	}

	Colors c;
	Half halves[2];
	int on = 0, hover = -1, focusAt = 0;
};

// ---------------------------------------------------------------------------
// Every language, ticked or not, in columns read downwards. Painted, not a
// hundred widgets: one font, one grid, nothing to drift out of line.
// ---------------------------------------------------------------------------

class Grid : public QWidget {
public:
	Grid(const Colors &colors, const CcPickerCopy &copy, const QList<Item> &list, const CcChoice *state,
	     QWidget *parent)
		: QWidget(parent),
		  c(colors),
		  t(copy),
		  items(list),
		  choice(state)
	{
		setFocusPolicy(Qt::StrongFocus);
		setMouseTracking(true);
		setAttribute(Qt::WA_Hover);
		setAccessibleName(copy.languages);
	}

	std::function<void(const QString &)> toggled, madeDefault;

	void setFit(const LanguageGridFit &f)
	{
		fit = f;
		setFixedHeight(items.isEmpty() ? EMPTY_H : fit.height());
		update();
	}
	// Not loaded (no connection when the dock started): a line to say so.
	static constexpr int EMPTY_H = 96;
	const LanguageGridFit &gridFit() const { return fit; }

	void setFilter(const QString &f)
	{
		filter = f.trimmed();
		const int first = firstMatch();
		if (!filter.isEmpty() && first >= 0)
			focusAt = first;
		update();
	}
	int firstMatch() const
	{
		for (int i = 0; i < items.size(); i++)
			if (!filter.isEmpty() && matches(i))
				return i;
		return -1;
	}
	void toggleAt(int i)
	{
		if (i >= 0 && i < items.size() && toggled)
			toggled(items[i].code);
	}
	int focusIndex() const { return focusAt; }
	// The narrowest a cell can be with text of `px`: the widest name with
	// its box, flag and tag, none of them cut.
	int neededWidth(int px) const
	{
		const QFontMetricsF name(pxFont(px)), flag(pxFont(px * 1.2)), tag(pxFont(px * 0.8));
		const qreal fixed = 2 * CELL_PAD + qRound(px * 1.05) + qRound(px * 0.6) + qRound(px * 0.45) + 6;
		qreal widest = 0;
		for (const Item &it : items) {
			qreal end = 0;
			if (it.support == CcSupport::None)
				end = tag.horizontalAdvance(t.linkOnly);
			else
				end = QFontMetricsF(pxFont(px * 0.74, QFont::Bold)).horizontalAdvance(t.ccTag) + 10;
			end = qMax(end, QFontMetricsF(pxFont(px * 0.74, QFont::Bold)).horizontalAdvance(t.linkTag) + 10);
			widest = qMax(widest, flag.horizontalAdvance(it.flag) + name.horizontalAdvance(it.name) + end);
		}
		return int(std::ceil(fixed + widest)) + 2;
	}
	void setFocusIndex(int i)
	{
		focusAt = qBound(0, i, int(items.size()) - 1);
		update();
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		if (items.isEmpty()) {
			p.setPen(c.muted);
			p.setFont(pxFont(fit.fontPx > 0 ? fit.fontPx : 13));
			p.drawText(rect(), Qt::AlignCenter, t.notLoaded);
			return;
		}
		for (int i = 0; i < items.size(); i++) {
			const bool dim = !filter.isEmpty() && !matches(i);
			p.setOpacity(dim ? 0.2 : 1.0);
			paintCell(p, i);
		}
		p.setOpacity(1.0);
		// What Enter in the search ticks: the first match, ringed.
		const int first = firstMatch();
		if (first >= 0 && !hasFocus()) {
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
		const bool onMake = at >= 0 && showsMakeCc(at) && makeCcRect(cellRect(at)).contains(e->position());
		if (at != hover || onMake != hoverMake) {
			hover = at;
			hoverMake = onMake;
			setCursor(at >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
			update();
		}
	}
	void leaveEvent(QEvent *) override
	{
		hover = -1;
		hoverMake = false;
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
		if (at < 0 || at != pressed || e->button() != Qt::LeftButton)
			return;
		focusAt = at;
		if (showsMakeCc(at) && makeCcRect(cellRect(at)).contains(e->position())) {
			if (madeDefault)
				madeDefault(items[at].code);
		} else {
			toggleAt(at);
		}
	}
	void keyPressEvent(QKeyEvent *e) override
	{
		int col = 0, row = 0;
		grid_cell(fit, focusAt, col, row);
		const int rows = qMax(1, fit.rows);
		switch (e->key()) {
		case Qt::Key_Up:
			setFocusIndex(focusAt - 1);
			return;
		case Qt::Key_Down:
			setFocusIndex(focusAt + 1);
			return;
		case Qt::Key_Left:
			if (col > 0)
				setFocusIndex(focusAt - rows);
			return;
		case Qt::Key_Right:
			if (focusAt + rows < items.size())
				setFocusIndex(focusAt + rows);
			return;
		case Qt::Key_Space:
			toggleAt(focusAt);
			return;
		default:
			QWidget::keyPressEvent(e);
		}
	}
	void focusInEvent(QFocusEvent *e) override
	{
		QWidget::focusInEvent(e);
		update();
	}
	void focusOutEvent(QFocusEvent *e) override
	{
		QWidget::focusOutEvent(e);
		update();
	}
	bool event(QEvent *e) override
	{
		if (e->type() == QEvent::ToolTip) {
			auto *he = static_cast<QHelpEvent *>(e);
			const int at = indexAt(he->pos());
			QString tip;
			if (at >= 0) {
				const Item &it = items[at];
				if (it.support == CcSupport::None)
					tip = QStringLiteral("%1: %2").arg(it.name, CcPickerCopy::tr("CC can't show it. Viewers get it on a link."));
				else if (it.support == CcSupport::Partial)
					tip = QStringLiteral("%1: %2").arg(it.name, t.someLetters);
			}
			if (tip.isEmpty())
				QToolTip::hideText();
			else
				QToolTip::showText(he->globalPos(), tip, this);
			return true;
		}
		return QWidget::event(e);
	}

private:
	// A word of the name starts with what is typed ("cre" finds Haitian
	// Creole), or it is the code.
	bool matches(int i) const
	{
		const Item &it = items[i];
		if (it.code.compare(filter, Qt::CaseInsensitive) == 0)
			return true;
		for (const QString &word : it.name.split(QRegularExpression(QStringLiteral("[\\s()-]+")), Qt::SkipEmptyParts))
			if (word.startsWith(filter, Qt::CaseInsensitive))
				return true;
		return it.name.startsWith(filter, Qt::CaseInsensitive);
	}
	qreal columnWidth() const
	{
		const int cols = qMax(1, fit.columns);
		return (width() - (cols - 1) * GRID_GAP_X) / qreal(cols);
	}
	QRectF cellRect(int i) const
	{
		int col = 0, row = 0;
		grid_cell(fit, i, col, row);
		const qreal w = columnWidth();
		return QRectF(col * (w + GRID_GAP_X), row * (fit.rowHeight + fit.gapY), w, fit.rowHeight);
	}
	int indexAt(const QPointF &pos) const
	{
		for (int i = 0; i < items.size(); i++)
			if (cellRect(i).contains(pos))
				return i;
		return -1;
	}
	// The hovered language, ticked, not the default, CC can show it: a
	// Make CC button at its end.
	bool showsMakeCc(int i) const
	{
		const Item &it = items[i];
		return hover == i && it.support != CcSupport::None && choice->extras.contains(it.code);
	}
	QRectF makeCcRect(const QRectF &cell) const
	{
		const QFont f = pxFont(fit.fontPx * 0.8, QFont::DemiBold);
		const int w = QFontMetrics(f).horizontalAdvance(t.makeCc) + 14;
		const qreal h = fit.rowHeight - 8;
		return QRectF(cell.right() - 4 - w, cell.top() + 4, w, h);
	}

	void paintCell(QPainter &p, int i) const
	{
		const Item &it = items[i];
		const QRectF r = cellRect(i).adjusted(0.5, 0.5, -0.5, -0.5);
		const bool isDefault = !choice->off() && choice->ccDefault == it.code;
		const bool ticked = isDefault || choice->extras.contains(it.code);
		const bool hot = hover == i;
		const qreal px = fit.fontPx, radius = qMin(8.0, r.height() * 0.3);
		if (isDefault) {
			p.setPen(Qt::NoPen);
			p.setBrush(c.primary);
		} else if (ticked) {
			p.setPen(QPen(alpha(c.brand, hot ? 170 : 120), 1));
			p.setBrush(alpha(c.brand, c.dark ? (hot ? 48 : 34) : (hot ? 32 : 22)));
		} else {
			p.setPen(Qt::NoPen);
			p.setBrush(hot ? alpha(c.fg, c.dark ? 16 : 12) : Qt::transparent);
		}
		p.drawRoundedRect(r, radius, radius);
		if (hasFocus() && focusAt == i) {
			p.setPen(QPen(c.brand, 2));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(r.adjusted(-1, -1, 1, 1), radius + 1, radius + 1);
		}

		const QColor ink = isDefault ? c.onPrimary : alpha(c.fg, ticked ? 240 : 210);
		const qreal pad = CELL_PAD;
		qreal x = r.left() + pad;
		// The box: ticked or not.
		const qreal s = qRound(px * 1.05);
		const QRectF box(x, r.center().y() - s / 2, s, s);
		if (isDefault) {
			p.setPen(Qt::NoPen);
			p.setBrush(c.onPrimary);
			p.drawRoundedRect(box, 3.5, 3.5);
			tick(p, box, c.primary);
		} else if (ticked) {
			p.setPen(Qt::NoPen);
			p.setBrush(c.primary);
			p.drawRoundedRect(box, 3.5, 3.5);
			tick(p, box, c.onPrimary);
		} else {
			p.setPen(QPen(alpha(c.fg, hot ? 150 : 95), 1.2));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(box.adjusted(0.6, 0.6, -0.6, -0.6), 3.5, 3.5);
		}
		x += s + qRound(px * 0.6);

		const QFont flagF = pxFont(px * 1.2);
		p.setFont(flagF);
		const int fw = QFontMetrics(flagF).horizontalAdvance(it.flag);
		p.setPen(ink);
		p.drawText(QRectF(x, r.top(), fw + 1, r.height()), Qt::AlignVCenter, it.flag);
		x += fw + qRound(px * 0.45);

		// The end: Use for CC (hovered), CC (the one it shows), LINK (on the
		// link), or which it can go on.
		qreal end = r.right() - pad;
		if (showsMakeCc(i)) {
			const QRectF b = makeCcRect(r);
			p.setPen(QPen(alpha(c.brand, hoverMake ? 255 : 170), 1));
			p.setBrush(hoverMake ? alpha(c.brand, 40) : Qt::transparent);
			p.drawRoundedRect(b.adjusted(0.5, 0.5, -0.5, -0.5), b.height() / 2, b.height() / 2);
			p.setFont(pxFont(px * 0.8, QFont::DemiBold));
			p.setPen(c.dark ? c.brand : c.primary);
			p.drawText(b, Qt::AlignCenter, t.makeCc);
			end = b.left() - 6;
		} else if (isDefault) {
			const QFont f = pxFont(px * 0.74, QFont::Bold);
			const int w = QFontMetrics(f).horizontalAdvance(t.ccTag) + 10;
			const qreal h = qRound(px * 1.15);
			const QRectF b(r.right() - pad - w + 2, r.center().y() - h / 2, w, h);
			p.setPen(QPen(alpha(c.onPrimary, 220), 1));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(b.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
			p.setFont(f);
			p.setPen(c.onPrimary);
			p.drawText(b, Qt::AlignCenter, t.ccTag);
			end = b.left() - 6;
		} else if (choice->extras.contains(it.code)) {
			const QFont f = pxFont(px * 0.74, QFont::Bold);
			const int w = QFontMetrics(f).horizontalAdvance(t.linkTag) + 10;
			const qreal h = qRound(px * 1.15);
			const QRectF b(r.right() - pad - w + 2, r.center().y() - h / 2, w, h);
			p.setPen(QPen(c.brand, 1.2));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(b.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
			p.setFont(f);
			p.setPen(c.dark ? c.brand : c.primary);
			p.drawText(b, Qt::AlignCenter, t.linkTag);
			end = b.left() - 6;
		} else if (it.support == CcSupport::None) {
			const QFont f = pxFont(px * 0.8);
			const int w = QFontMetrics(f).horizontalAdvance(t.linkOnly);
			p.setFont(f);
			p.setPen(alpha(c.muted, ticked ? 255 : 210));
			p.drawText(QRectF(r.right() - pad - w, r.top(), w + 1, r.height()), Qt::AlignVCenter, t.linkOnly);
			end = r.right() - pad - w - 6;
		} else {
			// Can go on CC: the same CC tag as the default's, quiet. (Some
			// letters drop for a few: the tooltip says so.)
			const QFont f = pxFont(px * 0.74, QFont::Bold);
			const int w = QFontMetrics(f).horizontalAdvance(t.ccTag) + 10;
			const qreal h = qRound(px * 1.15);
			const QRectF b(r.right() - pad - w + 2, r.center().y() - h / 2, w, h);
			const QColor quiet = alpha(c.fg, ticked ? 150 : 95);
			p.setPen(QPen(quiet, 1));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(b.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
			p.setFont(f);
			p.setPen(quiet);
			p.drawText(b, Qt::AlignCenter, t.ccTag);
			end = b.left() - 6;
		}

		const QFont nameF = pxFont(px, isDefault ? QFont::DemiBold : QFont::Normal);
		p.setFont(nameF);
		p.setPen(ink);
		const QString name = QFontMetrics(nameF).elidedText(it.name, Qt::ElideRight, int(end - x));
		p.drawText(QRectF(x, r.top(), end - x, r.height()), Qt::AlignVCenter, name);
	}

	Colors c;
	CcPickerCopy t;
	QList<Item> items;
	const CcChoice *choice;
	LanguageGridFit fit;
	QString filter;
	int hover = -1, pressed = -1, focusAt = 0;
	bool hoverMake = false;
};


// ---------------------------------------------------------------------------
// The modal: the captions guide's backdrop and panel; the title and the
// Default CC at the top, every language under them, the footer with what
// goes where, Cancel and Done.
// ---------------------------------------------------------------------------

constexpr int PAD = 24, RADIUS = 18, MAX_W = 1320, EDGE = 32, GRID_BOTTOM = 14, COMPACT_H = 820;

class Picker : public QDialog {
public:
	Picker(QWidget *from, QWidget *over, const CcPickerSetup &setup,
	       const std::function<void(const CcPickerResult &)> &done);

protected:
	void paintEvent(QPaintEvent *) override;
	void mousePressEvent(QMouseEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void showEvent(QShowEvent *e) override;
	bool eventFilter(QObject *o, QEvent *e) override;

private:
	void place();
	// `said`: what the last click couldn't do, in the footer until the next.
	void changed(const QString &said = QString());
	void showLinkChoice();
	void askBroadcast(const QRect &half);
	void finish(bool newBroadcast);
	QString nameOf(const QString &code) const;
	QString flagOf(const QString &code) const;

	Colors c;
	CcPickerCopy t;
	CcPickerSetup setup;
	CcChoice choice;
	LinkPick link;
	std::function<void(const CcPickerResult &)> onDone;
	QPointer<QWidget> over, from;
	QList<Item> items;
	QWidget *panel = nullptr, *header = nullptr, *band = nullptr, *gridHead = nullptr, *footer = nullptr;
	DefaultRow *defaults = nullptr;
	// What the grid chooses for: the CC button (false) or the link (true).
	Segmented *target = nullptr;
	Grid *grid = nullptr;
	QScrollArea *scroll = nullptr;
	QLineEdit *search = nullptr;
	QLabel *count = nullptr, *summary = nullptr, *why = nullptr, *intro = nullptr, *viewersGet = nullptr;
	// The footer's second line: `why`, or how viewers get the languages on
	// a link. Always its full height, so nothing moves as ticks change;
	// under the summary, or (narrow) under the buttons, full width.
	QWidget *second = nullptr;
	LinkChoice *linkChoice = nullptr;
	QBoxLayout *headerLayout = nullptr, *bandLayout = nullptr, *gridHeadLayout = nullptr, *footerLayout = nullptr;
	QVBoxLayout *summaryColumn = nullptr, *footerOuter = nullptr;
	QPushButton *cancelButton = nullptr;
	bool narrowFooter = false;
	// A short window (a 720 px screen): the intro left out, the gaps tighter.
	bool compact = false;
	void setCompact(bool on);
	QPushButton *doneButton = nullptr;
	int basePx = 13;
};

Picker::Picker(QWidget *fromWidget, QWidget *overWidget, const CcPickerSetup &s,
	       const std::function<void(const CcPickerResult &)> &done)
	: QDialog(overWidget, Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
	  c(Colors::of(fromWidget)),
	  t(CcPickerCopy::get()),
	  setup(s),
	  choice(s.choice),
	  link(s.link),
	  onDone(done),
	  over(overWidget),
	  from(fromWidget)
{
	for (const CcPickerLanguage &l : setup.languages)
		items << Item{l.name, l.code, l.flag.isEmpty() ? QStringLiteral("🏳") : l.flag, cc_support(l.code)};
	setObjectName("vsCcPicker");
	setAttribute(Qt::WA_TranslucentBackground);
	setAttribute(Qt::WA_DeleteOnClose);
	setModal(true);
	setWindowTitle(t.title);
	setAccessibleName(t.title);
	setAccessibleDescription(t.intro);
	setPalette(fromWidget->palette());

	const Theme theme = Theme::of(fromWidget);
	setStyleSheet(theme.stylesheet() + QStringLiteral(R"(
#vsCcPicker { background: transparent; }
#vsCcPanel, #vsCcScroll, #vsCcScroll > QWidget > QWidget { background: transparent; border: none; }
#vsCcPicker QLabel { background: transparent; border: none; }
QFrame#vsCcBand { background: %1; border: 1px solid %2; border-radius: 12px; }
#vsCcPicker QLineEdit#vsCcSearch { height: 30px; min-height: 30px; max-height: 30px; border-radius: 15px; padding: 0 12px; }
#vsCcScroll QScrollBar:vertical { background: transparent; width: 8px; margin: 2px 0; border: none; }
#vsCcScroll QScrollBar::handle:vertical { background: %3; border-radius: 4px; min-height: 28px; }
#vsCcScroll QScrollBar::add-line, #vsCcScroll QScrollBar::sub-line { height: 0; border: none; background: none; }
#vsCcScroll QScrollBar::add-page, #vsCcScroll QScrollBar::sub-page { background: none; }
)")
				   .arg(rgba(c.fg, c.dark ? 9 : 5), rgba(c.fg, c.dark ? 20 : 18), rgba(c.fg, 50)));

	panel = new QWidget(this);
	panel->setObjectName("vsCcPanel");
	{
		auto *probe = new QLabel(panel);
		probe->ensurePolished();
		basePx = qMax(11, QFontInfo(probe->font()).pixelSize());
		delete probe;
	}
	const QFont base = pxFont(basePx);
	// Labels sized by style sheet: OBS's theme's font size beats setFont().
	auto styled = [this](QLabel *l, qreal k, const QColor &ink, bool strong = false) {
		l->setStyleSheet(QStringLiteral("color: %1; font-size: %2px; font-weight: %3;")
					 .arg(rgba(ink, ink.alpha()), QString::number(qRound(basePx * k)),
					      strong ? QStringLiteral("600") : QStringLiteral("400")));
	};
	auto *pv = new QVBoxLayout(panel);
	pv->setContentsMargins(0, 0, 0, 0);
	pv->setSpacing(0);

	// Title, (i), ✕; the intro under them.
	header = new QWidget;
	auto *hv = new QVBoxLayout(header);
	headerLayout = hv;
	hv->setContentsMargins(PAD, PAD - 4, PAD - 10, 14);
	hv->setSpacing(4);
	auto *hh = new QHBoxLayout;
	hh->setContentsMargins(0, 0, 0, 0);
	hh->setSpacing(8);
	auto *heading = new QLabel(t.title);
	styled(heading, 1.38, c.fg, true);
	hh->addWidget(heading, 0, Qt::AlignVCenter);
	auto *info = new InfoButton(t.title);
	connect(info, &QAbstractButton::clicked, this, [this]() {
		if (from)
			showCaptionsGuide(from, over);
	});
	hh->addWidget(info, 0, Qt::AlignVCenter);
	hh->addStretch(1);
	auto *x = new CloseX(c, header);
	x->setAccessibleName(t.close);
	x->setToolTip(t.close);
	connect(x, &QAbstractButton::clicked, this, &QDialog::reject);
	hh->addWidget(x, 0, Qt::AlignTop);
	hv->addLayout(hh);
	intro = new QLabel(t.intro);
	intro->setWordWrap(true);
	styled(intro, 1, c.muted);
	auto *introRow = new QHBoxLayout;
	introRow->setContentsMargins(0, 0, 10, 0);
	introRow->addWidget(intro);
	hv->addLayout(introRow);
	pv->addWidget(header);

	// The CC button's language, in a band of its own.
	auto *bandWrap = new QWidget;
	auto *bw = new QVBoxLayout(bandWrap);
	bw->setContentsMargins(PAD, 0, PAD, 0);
	auto *bandFrame = new QFrame;
	bandFrame->setObjectName("vsCcBand");
	auto *bh = new QHBoxLayout(bandFrame);
	bandLayout = bh;
	bh->setContentsMargins(16, 12, 14, 12);
	bh->setSpacing(18);
	auto *labels = new QVBoxLayout;
	labels->setContentsMargins(0, 0, 0, 0);
	labels->setSpacing(1);
	auto *dl = new QLabel(t.defaultLabel);
	styled(dl, 1, c.fg, true);
	auto *dn = new QLabel(t.defaultNote);
	styled(dn, 0.88, c.muted);
	labels->addWidget(dl);
	labels->addWidget(dn);
	auto *labelBox = new QWidget;
	labelBox->setLayout(labels);
	labelBox->setFixedWidth(qMax(dl->sizeHint().width(), dn->sizeHint().width()) + 4);
	bh->addWidget(labelBox, 0, Qt::AlignTop);
	defaults = new DefaultRow(c, t, bandFrame);
	defaults->setFont(base);
	defaults->setAccessibleName(t.defaultLabel);
	defaults->chosen = [this](const QString &code) {
		choice = cc_pick(choice, code);
		changed();
	};
	bh->addWidget(defaults, 1);
	bw->addWidget(bandFrame);
	band = bandWrap;
	pv->addWidget(band);

	// LANGUAGES · n chosen, the legend, search.
	gridHead = new QWidget;
	auto *gh = new QHBoxLayout(gridHead);
	gridHeadLayout = gh;
	gh->setContentsMargins(PAD, 18, PAD, 10);
	gh->setSpacing(10);
	auto *eb = eyebrow(t.languages);
	gh->addWidget(eb, 0, Qt::AlignVCenter);
	target = new Segmented;
	target->addOption(t.ccTarget, false);
	target->addOption(t.linkTarget, true);
	target->setValue(setup.forLink);
	target->setFixedWidth(200);
	target->setAccessibleName(t.languages);
	connect(target, &Segmented::changed, this, [this]() { changed(); });
	gh->addWidget(target, 0, Qt::AlignVCenter);
	count = new QLabel;
	styled(count, 0.92, c.muted);
	gh->addWidget(count, 0, Qt::AlignVCenter);
	gh->addStretch(1);
	// The legend: each mark as the grid draws it, and what it means.
	auto legend = [&](QWidget *mark, const QString &text) {
		auto *h = new QHBoxLayout;
		h->setContentsMargins(0, 0, 0, 0);
		h->setSpacing(6);
		h->addWidget(mark, 0, Qt::AlignVCenter);
		auto *l = new QLabel(text);
		styled(l, 0.88, alpha(c.fg, c.dark ? 165 : 175));
		h->addWidget(l, 0, Qt::AlignVCenter);
		gh->addLayout(h);
	};
	{
		// The CC tag, as the grid draws it.
		auto *cc = new QLabel(t.ccTag);
		cc->setAlignment(Qt::AlignCenter);
		cc->setStyleSheet(QStringLiteral("color: %1; border: 1px solid %1; border-radius: 4px; padding: 0 4px; "
						 "font-weight: 700; font-size: %2px;")
					  .arg(rgba(c.fg, 95), QString::number(qRound(base.pixelSize() > 0 ? base.pixelSize() * 0.74 : 10))));
		legend(cc, t.legendCc);
	}
	gh->addSpacing(14);
	auto *lo = new QLabel(t.linkOnly);
	styled(lo, 0.8, c.muted);
	legend(lo, t.legendLink);
	gh->addSpacing(20);
	search = new QLineEdit;
	search->setObjectName("vsCcSearch");
	search->setPlaceholderText(t.search);
	search->setClearButtonEnabled(true);
	search->setMinimumWidth(150);
	search->setMaximumWidth(240);
	search->setFont(base);
	search->installEventFilter(this);
	gh->addWidget(search, 1, Qt::AlignVCenter);
	pv->addWidget(gridHead);

	grid = new Grid(c, t, items, &choice, nullptr);
	grid->toggled = [this](const QString &code) {
		// For the CC button: that one, or (clicked again) none. For the
		// link: on or off it. What can't be done is said in the footer.
		QString said;
		if (target->value().toBool()) {
			if (code == choice.ccDefault)
				said = CcPickerCopy::tr("%1 is on the CC button. Change it above.").arg(nameOf(code));
			choice = link_toggle(choice, code);
		} else if (code == choice.ccDefault) {
			choice = cc_pick(choice, QString::fromLatin1(CC_OFF));
		} else {
			if (!cc_can_default(code))
				said = CcPickerCopy::tr("CC can't show %1. Pick for Link to share it there.").arg(nameOf(code));
			choice = cc_pick(choice, code);
		}
		changed(said);
	};
	grid->madeDefault = [this](const QString &code) {
		choice = cc_pick(choice, code);
		changed();
	};
	connect(search, &QLineEdit::textChanged, grid, [this](const QString &text) { grid->setFilter(text); });
	scroll = new QScrollArea;
	scroll->setObjectName("vsCcScroll");
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidgetResizable(true);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setFocusPolicy(Qt::NoFocus);
	scroll->viewport()->setAutoFillBackground(false);
	auto *gridBox = new QWidget;
	gridBox->setAutoFillBackground(false);
	auto *gb = new QVBoxLayout(gridBox);
	gb->setContentsMargins(PAD - CELL_PAD, 0, PAD - CELL_PAD, GRID_BOTTOM);
	gb->addWidget(grid);
	gb->addStretch(1);
	scroll->setWidget(gridBox);
	pv->addWidget(scroll, 1);

	// What goes where; Cancel, Done.
	footer = new QWidget;
	footerOuter = new QVBoxLayout(footer);
	footerOuter->setContentsMargins(PAD, 16, PAD, PAD - 4);
	footerOuter->setSpacing(2);
	auto *fh = new QHBoxLayout;
	footerLayout = footerOuter;
	fh->setContentsMargins(0, 0, 0, 0);
	fh->setSpacing(10);
	summaryColumn = new QVBoxLayout;
	summaryColumn->setContentsMargins(0, 0, 0, 0);
	summaryColumn->setSpacing(0);
	summary = new QLabel;
	summary->setTextFormat(Qt::RichText);
	styled(summary, 1, c.fg);
	summaryColumn->addWidget(summary);
	second = new QWidget;
	auto *sh = new QHBoxLayout(second);
	sh->setContentsMargins(0, 0, 0, 0);
	// 8 px from the words to the pill's edge, past its ring room.
	sh->setSpacing(8 - LinkChoice::RING);
	why = new QLabel;
	styled(why, 0.92, c.muted);
	sh->addWidget(why, 0, Qt::AlignVCenter);
	viewersGet = new QLabel(t.viewersGet);
	styled(viewersGet, 0.92, c.muted);
	sh->addWidget(viewersGet, 0, Qt::AlignVCenter);
	linkChoice = new LinkChoice(c, second);
	linkChoice->setFont(base);
	linkChoice->setAccessibleName(t.viewersGet);
	linkChoice->streamChosen = [this]() {
		link = LinkPick();
		showLinkChoice();
	};
	linkChoice->broadcastAsked = [this](const QRect &half) { askBroadcast(half); };
	sh->addWidget(linkChoice, 0, Qt::AlignVCenter);
	sh->addStretch(1);
	// As tall as the choice, whichever it shows.
	second->setFixedHeight(linkChoice->sizeHint().height());
	summaryColumn->addWidget(second);
	fh->addLayout(summaryColumn, 1);
	auto *cancel = new QPushButton(t.cancel);
	cancelButton = cancel;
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
	doneButton->setDefault(true);
	doneButton->setAutoDefault(true);
	connect(doneButton, &QPushButton::clicked, this, [this]() { finish(false); });
	fh->addWidget(doneButton, 0, Qt::AlignVCenter);
	footerOuter->addLayout(fh);
	pv->addWidget(footer);

	setTabOrder(target, search);
	setTabOrder(search, grid);
	setTabOrder(grid, defaults);
	setTabOrder(defaults, linkChoice);
	setTabOrder(linkChoice, cancel);
	setTabOrder(cancel, doneButton);
	setTabOrder(doneButton, x);
	setTabOrder(x, info);

	changed();
	if (over)
		over->installEventFilter(this);
	place();
}

QString Picker::nameOf(const QString &code) const
{
	if (code.isEmpty())
		return setup.spokenName.isEmpty() ? t.asSpoken : setup.spokenName;
	for (const Item &it : items)
		if (it.code == code)
			return it.name;
	return code;
}

QString Picker::flagOf(const QString &code) const
{
	if (code.isEmpty())
		return QString();
	for (const Item &it : items)
		if (it.code == code)
			return it.flag;
	return QString();
}

// The choice changed: the CC button's pills, the count, the footer.
void Picker::changed(const QString &said)
{
	// Off, As spoken, then the ticked languages in the grid's order.
	QList<DefaultRow::Pill> pills;
	pills << DefaultRow::Pill{QString::fromLatin1(CC_OFF), t.off, QString(), QString(), true, QString()};
	{
		DefaultRow::Pill p{QString(), t.asSpoken, setup.spokenName, QStringLiteral("🌐"), true, QString()};
		if (!setup.spoken.isEmpty() && cc_support(setup.spoken) == CcSupport::None) {
			p.sub = CcPickerCopy::tr("%1, CC can't show it").arg(setup.spokenName);
			p.enabled = false;
			p.tip = CcPickerCopy::tr("You speak %1, which CC can't show. Choose a language to translate into.")
					.arg(setup.spokenName);
		}
		pills << p;
	}
	int n = 0;
	for (const Item &it : items) {
		if (!choice.chosen(it.code))
			continue;
		n++;
		DefaultRow::Pill p{it.code, it.name, QString(), it.flag, it.support != CcSupport::None, QString()};
		if (!p.enabled) {
			p.sub = t.linkOnly;
			p.tip = CcPickerCopy::tr("CC can't show %1. Viewers get it on a link.").arg(it.name);
		}
		pills << p;
	}
	// Codes chosen that the list doesn't have (not loaded): kept, shown by code.
	for (const QString &code : cc_languages(choice))
		if (!code.isEmpty() && std::none_of(items.begin(), items.end(), [&](const Item &it) { return it.code == code; }))
			pills << DefaultRow::Pill{code, code, QString(), QString(), cc_can_default(code), QString()};
	defaults->setPills(pills, choice.ccDefault, n == 0 && !target->value().toBool());
	count->setText(choice.extras.isEmpty() ? t.noneChosen : t.chosen.arg(choice.extras.size()));

	const CaptionPlan plan = plan_captions(choice, setup.spoken);
	auto strong = [this](const QString &s) {
		return QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>")
			.arg(rgba(c.fg, c.dark ? 235 : 230), s.toHtmlEscaped());
	};
	auto label = [this](const QString &s) {
		return QStringLiteral("<span style=\"color:%1;\">%2</span>").arg(c.muted.name(), s.toHtmlEscaped());
	};
	const QString gap = QStringLiteral("&nbsp;&nbsp;&nbsp;");
	QString line, sub;
	if (choice.none()) {
		line = strong(CcPickerCopy::tr("CC is off."));
		sub = CcPickerCopy::tr("Pick a language for the CC button, or for a link.");
	} else {
		QString cc;
		if (plan.cc) {
			const QString flag = choice.ccDefault.isEmpty() ? QStringLiteral("🌐") : flagOf(choice.ccDefault);
			const QString name = choice.ccDefault.isEmpty() && !setup.spokenName.isEmpty()
						     ? CcPickerCopy::tr("As spoken (%1)").arg(setup.spokenName)
						     : nameOf(choice.ccDefault);
			cc = strong((flag.isEmpty() ? QString() : flag + QLatin1Char(' ')) + name);
		} else if (choice.off()) {
			cc = strong(t.off);
		} else {
			cc = strong(CcPickerCopy::tr("Nothing"));
		}
		line = label(CcPickerCopy::tr("CC button")) + QStringLiteral("&nbsp;&nbsp;") + cc;
		if (!plan.extras.isEmpty()) {
			QStringList names;
			for (const QString &code : plan.extras)
				names << nameOf(code);
			const int shown = 6;
			QString list = QStringList(names.mid(0, shown)).join(QStringLiteral(", "));
			if (names.size() > shown)
				list = CcPickerCopy::tr("%1 and %2 more").arg(list).arg(names.size() - shown);
			line += gap + label(QStringLiteral("·")) + gap + label(CcPickerCopy::tr("Link")) +
				QStringLiteral("&nbsp;&nbsp;") + strong(list);
		}
		if (!plan.cc && !choice.off())
			sub = CcPickerCopy::tr("CC can't show %1. Choose a language CC can show, or Off.")
				      .arg(nameOf(choice.ccDefault));
		else if (!plan.dropsLetters.isEmpty() && !plan.offerPlayer)
			sub = CcPickerCopy::tr("CC drops some %1 letters.").arg(nameOf(plan.dropsLetters.value(0)));
		else if (!plan.offerPlayer)
			sub = t.oneLanguage;
	}
	if (!said.isEmpty())
		sub = said;
	summary->setText(line);
	why->setText(sub);
	why->setStyleSheet(QStringLiteral("color: %1; font-size: %2px;")
				   .arg((!plan.cc && !choice.off() ? c.warn : c.muted).name())
				   .arg(qRound(basePx * 0.92)));
	// Anything on a link (and nothing wrong to say): how viewers get it.
	const bool asking = sub.isEmpty();
	why->setVisible(!asking);
	viewersGet->setVisible(asking);
	linkChoice->setVisible(asking);
	showLinkChoice();
	grid->update();
	// The pills can wrap to another line.
	if (isVisible())
		place();
}

// The link's two halves as picked: this stream's (the player, or captions
// to read with audio only) and the broadcast's, named by its link.
void Picker::showLinkChoice()
{
	LinkChoice::Half stream{setup.sendVideo ? t.streamPlayer : t.streamCaptions, t.madeAtStart};
	LinkChoice::Half broadcast{t.aBroadcast, QString()};
	const bool onBroadcast = link.kind == LinkPick::Broadcast && !link.broadcastId.isEmpty();
	if (onBroadcast) {
		broadcast.label = CcPickerCopy::tr("Your broadcast");
		for (const CcPickerBroadcast &b : setup.broadcasts)
			if (b.id == link.broadcastId) {
				QString url = b.url;
				url.remove(QRegularExpression(QStringLiteral("^https?://")));
				broadcast.label = url.isEmpty() ? b.name : url;
			}
	}
	linkChoice->set(stream, broadcast, onBroadcast);
	linkChoice->setAccessibleDescription(onBroadcast ? broadcast.label : stream.label);
	linkChoice->setToolTip(onBroadcast ? CcPickerCopy::tr("Same link every stream")
					   : CcPickerCopy::tr("A new link each stream, made when you start transcribing"));
}

// The broadcast's half: the broadcasts, the one picked ticked, then New
// broadcast…, which keeps all this as Done does and opens the editor.
void Picker::askBroadcast(const QRect &half)
{
	const Theme theme = Theme::of(this);
	auto *menu = new QMenu(this);
	menu->setAttribute(Qt::WA_DeleteOnClose);
	menu->setWindowFlags(menu->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
	menu->setAttribute(Qt::WA_TranslucentBackground);
	menu->setFont(pxFont(basePx));
	const QString on = c.dark ? QStringLiteral("#6aaee6") : theme.primary;
	const QString onText = c.dark ? QStringLiteral("#13142b") : QStringLiteral("#ffffff");
	menu->setStyleSheet(QStringLiteral(R"(
QMenu { background: %1; border: 1px solid %2; border-radius: 16px; padding: 4px 2px; color: %3; }
QMenu::item { background: transparent; border-radius: 13px; margin: 1px 2px; padding: 6px 16px 6px 10px; }
QMenu::item:selected { background: %4; color: %5; }
QMenu::item:disabled { color: %6; }
QMenu::icon { padding-left: 10px; }
QMenu::separator { height: 1px; background: %7; margin: 4px 14px; }
QMenu::right-arrow { image: none; }
)")
				    .arg(mix(c.panel, c.fg, c.dark ? 0.05 : 0.0).name(), rgba(c.fg, c.dark ? 34 : 30), rgba(c.fg, 235), on, onText, c.muted.name(),
					 rgba(c.fg, 22)));
	// A tick by the broadcast picked; the same room by the others, so
	// the names line up.
	const qreal dpr = devicePixelRatioF();
	auto tickIcon = [&](bool ticked, const QColor &ink) {
		QPixmap pm(QSize(14, 14) * dpr);
		pm.setDevicePixelRatio(dpr);
		pm.fill(Qt::transparent);
		if (ticked) {
			QPainter p(&pm);
			p.setRenderHint(QPainter::Antialiasing);
			QPen pen(ink, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
			p.setPen(pen);
			const QPointF pts[3] = {{2.5, 7.5}, {5.8, 10.6}, {11.8, 3.8}};
			p.drawPolyline(pts, 3);
		}
		return pm;
	};
	for (const CcPickerBroadcast &b : setup.broadcasts) {
		const bool picked = link.kind == LinkPick::Broadcast && link.broadcastId == b.id;
		QIcon icon;
		icon.addPixmap(tickIcon(picked, c.brand), QIcon::Normal);
		icon.addPixmap(tickIcon(picked, QColor(onText)), QIcon::Active);
		QAction *a = menu->addAction(icon, b.name.isEmpty() ? b.url : b.name);
		a->setToolTip(b.url);
		const QString id = b.id;
		connect(a, &QAction::triggered, this, [this, id]() {
			link.kind = LinkPick::Broadcast;
			link.broadcastId = id;
			showLinkChoice();
		});
	}
	if (!setup.broadcasts.isEmpty())
		menu->addSeparator();
	QAction *make = menu->addAction(tickIcon(false, c.brand), t.newBroadcast);
	connect(make, &QAction::triggered, this, [this]() { finish(true); });
	menu->setToolTipsVisible(true);

	// Under the half, its left edge on the half's; above it when the
	// screen ends first.
	const QSize size = menu->sizeHint();
	QPoint at(half.left(), half.bottom() + 6);
	if (QScreen *screen = this->screen()) {
		const QRect avail = screen->availableGeometry();
		if (at.y() + size.height() > avail.bottom())
			at.setY(half.top() - 6 - size.height());
		at.setX(qMin(at.x(), avail.right() - size.width()));
	}
	menu->popup(at);
}

// Done (or New broadcast…): the languages, the Default CC and the link,
// together.
void Picker::finish(bool newBroadcast)
{
	CcPickerResult r;
	r.choice = choice;
	r.link = link;
	r.newBroadcast = newBroadcast;
	const auto done = onDone;
	accept();
	if (done)
		done(r);
}

void Picker::setCompact(bool on)
{
	compact = on;
	intro->setVisible(!on);
	headerLayout->setContentsMargins(PAD, on ? 16 : PAD - 4, PAD - 10, on ? 12 : 14);
	bandLayout->setContentsMargins(16, on ? 8 : 12, 14, on ? 8 : 12);
	gridHeadLayout->setContentsMargins(PAD, on ? 12 : 18, PAD, on ? 8 : 10);
	footerLayout->setContentsMargins(PAD, on ? 12 : 16, PAD, on ? 14 : PAD - 4);
}

void Picker::place()
{
	QWidget *host = over ? over->window() : nullptr;
	if (host)
		setGeometry(host->geometry());
	setCompact(height() < COMPACT_H);
	const int w = qMin(MAX_W, width() - 2 * EDGE);
	const int room = height() - 2 * (compact ? 12 : 24);
	panel->resize(w, room);
	panel->layout()->activate();
	const int gridW = w - 2 * (PAD - CELL_PAD);
	// The link's choice beside the buttons when it fits; else on a line of
	// its own under them. Either way the same height whatever is ticked.
	{
		const int beside = w - 2 * PAD - cancelButton->sizeHint().width() - doneButton->sizeHint().width() - 2 * 10;
		const int needs = viewersGet->sizeHint().width() + (8 - LinkChoice::RING) + linkChoice->widest();
		const bool narrow = needs > beside;
		if (narrow != narrowFooter) {
			narrowFooter = narrow;
			(narrow ? static_cast<QBoxLayout *>(summaryColumn) : footerOuter)->removeWidget(second);
			(narrow ? static_cast<QBoxLayout *>(footerOuter) : summaryColumn)->addWidget(second);
		}
	}
	auto tall = [w](QWidget *part) {
		part->layout()->activate();
		const int hfw = part->hasHeightForWidth() ? part->heightForWidth(w) : -1;
		return hfw > 0 ? hfw : part->sizeHint().height();
	};
	const int fixed = tall(header) + tall(band) + tall(gridHead) + tall(footer);
	const int avail = qMax(80, room - fixed - GRID_BOTTOM);
	const LanguageGridFit fit = fit_language_grid(int(items.size()), gridW, avail, basePx, 10,
						      [this](int px) { return grid->neededWidth(px); });
	grid->setFit(fit);
	scroll->setVerticalScrollBarPolicy(fit.scrolls ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
	const int h = qMin(room, fixed + grid->height() + GRID_BOTTOM);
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
	if (o == over && (e->type() == QEvent::Move || e->type() == QEvent::Resize))
		place();
	if (o == search && e->type() == QEvent::KeyPress) {
		auto *ke = static_cast<QKeyEvent *>(e);
		// Type, Enter: the first match ticked (or unticked), ready for the next.
		if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) && !search->text().trimmed().isEmpty()) {
			const int first = grid->firstMatch();
			if (first >= 0) {
				grid->toggleAt(first);
				search->selectAll();
			}
			return true;
		}
		if (ke->key() == Qt::Key_Escape && !search->text().isEmpty()) {
			search->clear();
			return true;
		}
		if (ke->key() == Qt::Key_Down) {
			const int first = grid->firstMatch();
			grid->setFocusIndex(first >= 0 ? first : 0);
			grid->setFocus(Qt::TabFocusReason);
			return true;
		}
	}
	return QDialog::eventFilter(o, e);
}

void Picker::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	p.fillRect(rect(), QColor(0, 0, 0, c.dark ? 130 : 90));
	const QRectF r = QRectF(panel->geometry());
	p.setPen(Qt::NoPen);
	for (int i = 14; i > 0; i--) {
		p.setBrush(QColor(0, 0, 0, c.dark ? 7 : 4));
		p.drawRoundedRect(r.adjusted(-i, -i + 10, i, i + 10), RADIUS + i, RADIUS + i);
	}
	p.setPen(QPen(alpha(c.fg, c.dark ? 30 : 24), 1));
	p.setBrush(c.panel);
	p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), RADIUS, RADIUS);
	// A hairline over the footer.
	p.setPen(QPen(alpha(c.fg, c.dark ? 22 : 20), 1));
	const qreal bottom = r.top() + footer->geometry().top();
	p.drawLine(QPointF(r.left() + 1, bottom + 0.5), QPointF(r.right() - 1, bottom + 0.5));
}

void Picker::mousePressEvent(QMouseEvent *e)
{
	if (!panel->geometry().contains(e->position().toPoint()))
		reject();
	else
		QDialog::mousePressEvent(e);
}

} // namespace

QDialog *showCcPicker(QWidget *from, QWidget *over, const CcPickerSetup &setup,
		      const std::function<void(const CcPickerResult &)> &done)
{
	auto *d = new Picker(from, over ? over : from->window(), setup, done);
	d->show();
	d->raise();
	d->activateWindow();
	return d;
}

} // namespace ui
