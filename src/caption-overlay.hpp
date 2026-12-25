#pragma once

#include <QColor>
#include <QPointer>
#include <QWidget>

// Captions drawn over OBS's preview and nowhere else. The preview is a
// native surface (Metal/D3D/GL), so a child widget would sit under it; this
// is a frameless, see-through tool window of the main window that follows
// the preview's place on screen. Nothing here touches a scene or the
// rendered frame, so the stream and recordings never carry the captions.
class CaptionOverlay : public QWidget {
	Q_OBJECT

public:
	// The overlay for the main window's preview, or null when the preview
	// widget is not found (a frontend that renamed it).
	static CaptionOverlay *attach();

	// `speaker` ("Speaker 2", a name) leads the words in brand blue; empty
	// words clear the caption.
	void setCaption(const QString &speaker, const QString &text);
	// The caption box's colour; invalid: VocalStack navy at 75 %.
	void setBackground(const QColor &color);

	// The overlay's picture for a preview of `size`: the caption in its box
	// and, over it, the tag that says only the streamer sees it. Returns
	// the tag's place (the dock test holds it inside the preview in every
	// language).
	static QRectF draw(QPainter &p, const QSize &size, const QString &speaker, const QString &caption,
			   const QColor &background);

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;
	void paintEvent(QPaintEvent *event) override;

private:
	explicit CaptionOverlay(QWidget *mainWindow, QWidget *preview);
	void follow();

	QPointer<QWidget> preview;
	QString speaker, caption;
	QColor background;
};
