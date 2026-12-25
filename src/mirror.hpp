#pragma once

#include <QPainter>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QWidget>

namespace ui {

// A widget painted by hand, where the interface is laid out right to left
// (Arabic, Hebrew, Persian, Urdu in an OBS that lays out so): its picture is
// the left-to-right one mirrored, with its words, ticks and logos the right
// way round. The painter is flipped once, so every shape drawn where it
// stands left to right lands mirrored; what reads one way only goes through
// text() and upright(). Left to right, it changes nothing.
class Mirror {
public:
	Mirror(QPainter &painter, const QWidget *widget)
		: p(painter),
		  width(widget->width()),
		  on(widget->layoutDirection() == Qt::RightToLeft)
	{
		// Once: a part of the same picture drawn by another function finds
		// the painter flipped already.
		if (on && p.worldTransform().m11() > 0)
			flip();
	}

	// Words in the box they have left to right. (Their alignment in it
	// follows the painter's direction by itself.)
	void text(const QRectF &box, int flags, const QString &words)
	{
		if (!on) {
			p.drawText(box, flags, words);
			return;
		}
		flip();
		p.drawText(QRectF(width - box.right(), box.top(), box.width(), box.height()), flags, words);
		flip();
	}

	// Something within `box` that is not mirrored: draw(where it is now).
	template <typename Draw> void upright(const QRectF &box, Draw draw)
	{
		if (!on) {
			draw(box);
			return;
		}
		flip();
		draw(QRectF(width - box.right(), box.top(), box.width(), box.height()));
		flip();
	}

private:
	void flip()
	{
		p.translate(width, 0);
		p.scale(-1, 1);
	}

	QPainter &p;
	const int width;
	const bool on;
};

// A point of a widget painted so (where the pointer is), as it stands left
// to right.
inline QPointF unmirrored(const QWidget *widget, const QPointF &at)
{
	return widget->layoutDirection() == Qt::RightToLeft ? QPointF(widget->width() - at.x(), at.y()) : at;
}

}
