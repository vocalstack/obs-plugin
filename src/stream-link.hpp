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

// Under the Link row, when languages go on a link: one line that says how
// viewers get them, as chosen in the languages picker. This
// stream's link, made at Start (Undo); being made, or failed (Try again),
// while live; a broadcast's link (Copy, Open ↗); or, with nothing chosen
// (undone, or settings from before it was asked), No link yet and Create. Always one line, the same height. Words only; the dock acts.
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
	struct State {
		StreamLink kind = StreamLink::Video;
		Phase phase = Phase::Unchosen;
		QString url, error;
	};

	explicit StreamLinkOffer(QWidget *parent = nullptr);
	void setState(const State &state);

	// The words, for a kind (the live card names the link the same way).
	static QString linkName(StreamLink kind);

signals:
	// Undo: no link at Start. Try again: make it again. Create: this
	// stream's link, at Start, or now while live.
	void undo();
	void retry();
	void create();

private:
	ElidedLabel *status;
	QToolButton *undoButton, *retryButton, *createButton;
	LinkLine *link;
};

} // namespace ui
