#pragma once

#include <QStringList>
#include <QWidget>
#include <QString>

#include <functional>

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

// What the Viewer link row says when this stream's link could not be made:
// why, and Try again (the link "retry"). For ui::NoteMark, in `w`'s theme.
QString linkFailure(const QWidget *w, const QString &error);

// Under the Viewer link row's options, for a chosen broadcast's link (there
// while the broadcast is chosen, so no switch brings it or takes it away):
// how many have it open, while captions run, and its QR code for the scene.
// Words only; the dock acts.
class StreamLinkOffer : public QWidget {
	Q_OBJECT

public:
	// The link's QR code as a source in the scene: to be added, or there.
	enum class Qr { None, Add, InScene };
	struct State {
		// How many have the link open now (-1: not known, as before
		// captions run).
		int viewers = -1;
		Qr qr = Qr::None;
		// Whether there is anything of it to show.
		bool shows() const { return viewers >= 0 || qr != Qr::None; }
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
	// Add QR code to scene.
	void addQr();

protected:
	void resizeEvent(QResizeEvent *event) override;

private:
	void showQr(); // the QR code's words: to add it (fewer beside the count), or that it is there; and what they say on hover
	ElidedLabel *viewers;
	QToolButton *qrButton;
	Qr qr = Qr::None;
	bool noScene = false;
	bool toProgram = false, onAir = false;
};

} // namespace ui
