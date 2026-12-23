#pragma once

#include "caption-plan.hpp"

#include <QStringList>
#include <QWidget>
#include <QString>

#include <functional>

class QToolButton;

namespace ui {

class ElidedLabel;

// A link on one line: the address (middle elided, selectable), Copy and
// Open ↗.
class LinkLine : public QWidget {
	Q_OBJECT

public:
	explicit LinkLine(QWidget *parent = nullptr);
	void setUrl(const QString &url);
	QString url() const { return address; }

private:
	ElidedLabel *label;
	QToolButton *copy, *open;
	QString address;
};

// Under the Viewer link row, when there is a link or languages go on one:
// one line that says how viewers get them, as chosen in the languages
// picker. This stream's link, made at Start (Undo); being made, or failed
// (Try again), while live; a link that is there, a broadcast's or this
// stream's own (Copy, Open ↗), before captions run and while they do; or,
// with nothing chosen (undone, or settings from before it was asked), No
// viewer link yet and Create. That line is always the same height. Under a
// link that is there, a second line when it has something to say: how many
// have the link open, and its QR code for the scene. Words only; the dock
// acts. Every kind is a "viewer link"; what a kind opens is said on hover.
class StreamLinkOffer : public QWidget {
	Q_OBJECT

public:
	enum class Phase {
		Unchosen, // on a link, no link chosen: Create
		Armed,    // idle: made when transcribing starts
		Making,   // live: being made
		Ready,    // the link is in `url`
		Failed,   // making it failed: `error`, Try again
	};
	// The link's QR code as a source in the scene: not offered (the source
	// shows a broadcast's link only), to be added, or there.
	enum class Qr { None, Add, InScene };
	struct State {
		StreamLink kind = StreamLink::Video;
		Phase phase = Phase::Unchosen;
		QString url, error;
		// With a link that is there: how many have it open now (-1: not
		// known, as before captions run), and its QR code.
		int viewers = -1;
		Qr qr = Qr::None;
	};

	explicit StreamLinkOffer(QWidget *parent = nullptr);
	void setState(const State &state);

	// What a kind of viewer link opens: the broadcast's page, the video
	// with captions, or the captions to read.
	static QString kindHint(StreamLink kind);

	// Add QR code to scene found no scene: said in its place for a moment.
	void sayNoScene();
	// Studio mode: the QR code goes on the Program scene, and its words
	// say so, as On video's button does of the captions. `onAir`: OBS
	// streams or records, so it is seen at once.
	void setProgram(bool studio, bool onAir);

signals:
	// Undo: no link at Start. Try again: make it again. Create: this
	// stream's link, at Start, or now while live.
	void undo();
	void retry();
	void create();
	// Add QR code to scene.
	void addQr();

protected:
	void resizeEvent(QResizeEvent *event) override;

private:
	void showQr(); // the QR code's words: to add it (fewer beside the count), or that it is there; and what they say on hover
	ElidedLabel *status, *viewers;
	QToolButton *undoButton, *retryButton, *createButton, *qrButton;
	LinkLine *link;
	QWidget *second;
	Qr qr = Qr::None;
	bool noScene = false;
	bool toProgram = false, onAir = false;
};

} // namespace ui
