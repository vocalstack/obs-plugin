#pragma once

#include "ui.hpp"

#include <QAbstractButton>
#include <QApplication>
#include <QColor>
#include <QEvent>
#include <QFont>
#include <QPainter>
#include <QWidget>

// What the full-window pickers (a language, or several) share:
// their colours, fonts, the ✕, the tick, the dimmed backdrop and card.

namespace ui {
namespace picker {

inline QColor alpha(QColor c, int a)
{
	c.setAlpha(a);
	return c;
}

inline QColor mix(const QColor &a, const QColor &b, qreal t)
{
	return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
				float(a.blueF() + (b.blueF() - a.blueF()) * t), 1.0f);
}

inline QString rgba(const QColor &c, int a)
{
	return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(a);
}

inline QFont pxFont(qreal px, QFont::Weight weight = QFont::Normal)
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
inline void tick(QPainter &p, const QRectF &box, const QColor &ink)
{
	QPen pen(ink, qMax(1.4, box.width() / 8.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	const qreal w = box.width();
	const QPointF pts[3] = {box.topLeft() + QPointF(w * 0.24, w * 0.52), box.topLeft() + QPointF(w * 0.43, w * 0.70),
				box.topLeft() + QPointF(w * 0.77, w * 0.32)};
	p.drawPolyline(pts, 3);
}

// The window dimmed, and the card on it with its soft shadow.
inline void paintBackdrop(QPainter &p, const QRect &all, const QRectF &card, const Colors &c, int radius)
{
	p.fillRect(all, QColor(0, 0, 0, c.dark ? 130 : 90));
	p.setPen(Qt::NoPen);
	for (int i = 14; i > 0; i--) {
		p.setBrush(QColor(0, 0, 0, c.dark ? 7 : 4));
		p.drawRoundedRect(card.adjusted(-i, -i + 10, i, i + 10), radius + i, radius + i);
	}
	p.setPen(QPen(alpha(c.fg, c.dark ? 30 : 24), 1));
	p.setBrush(c.panel);
	p.drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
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

} // namespace picker
} // namespace ui
