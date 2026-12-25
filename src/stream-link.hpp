#pragma once

#include <QStringList>
#include <QWidget>
#include <QString>

#include <functional>

class QLabel;
class QToolButton;

class QBoxLayout;

namespace ui {

class ElidedLabel;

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

// Under the Viewer link row's Translate, only what there is to show. A link
// that is there, a broadcast's or this stream's own: its address, Copy and
// Open ↗, and under it, when it has something to say, how many have it open
// and its QR code for the scene. Or, while captions run, that this stream's
// link could not be made, in the warning colour, with Try again at its end.
// Nothing while there is no link yet or one is being made. Words only; the
// dock acts.
class StreamLinkOffer : public QWidget {
	Q_OBJECT

public:
	enum class Phase {
		None,   // no link yet, or one being made: nothing to show
		Ready,  // the link is in `url`
		Failed, // making it failed: `error`, Try again
	};
	// The link's QR code as a source in the scene: not offered (the source
	// shows a broadcast's link only), to be added, or there.
	enum class Qr { None, Add, InScene };
	struct State {
		Phase phase = Phase::None;
		QString url, error;
		// With a link that is there: how many have it open now (-1: not
		// known, as before captions run), and its QR code.
		int viewers = -1;
		Qr qr = Qr::None;
		// Whether there is anything of it to show.
		bool shows() const { return phase == Phase::Failed || (phase == Phase::Ready && !url.isEmpty()); }
	};

	explicit StreamLinkOffer(QWidget *parent = nullptr);
	void setState(const State &state);

	// Add QR code to scene found no scene: said in its place for a moment.
	void sayNoScene();
	// Studio mode: the QR code goes on the Program scene, and its words
	// say so, as On video's switch does of the captions on hover. `onAir`:
	// OBS streams or records, so it is seen at once.
	void setProgram(bool studio, bool onAir);

signals:
	// Try again: make this stream's link again.
	void retry();
	// Add QR code to scene.
	void addQr();

protected:
	void resizeEvent(QResizeEvent *event) override;

private:
	void showQr(); // the QR code's words: to add it (fewer beside the count), or that it is there; and what they say on hover
	QLabel *failure;
	ElidedLabel *viewers;
	QToolButton *qrButton;
	LinkLine *link;
	QWidget *second;
	Qr qr = Qr::None;
	bool noScene = false;
	bool toProgram = false, onAir = false;
};

} // namespace ui
