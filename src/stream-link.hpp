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

// Under the CC button's row, when its languages go on a link: one line
// that says how viewers get them, as chosen in the CC picker. This
// stream's link, made at Start (Undo); being made, or failed (Try again),
// while live; a broadcast's link (Copy, Open ↗); or, with nothing chosen
// (settings from before it was asked), the languages without a link and
// Choose. Always one line, the same height. Words only; the dock acts.
class StreamLinkOffer : public QWidget {
	Q_OBJECT

public:
	enum class Phase {
		Unchosen, // on a link, no link chosen: Choose
		Armed,    // idle: made when transcribing starts
		Making,   // live: being made
		Ready,    // the link is in `url`
		Failed,   // making it failed: `error`, Try again
	};
	struct State {
		StreamLink kind = StreamLink::Video;
		Phase phase = Phase::Unchosen;
		QString url, error;
		// Unchosen: the languages on the link, by name.
		QStringList languages;
	};

	explicit StreamLinkOffer(QWidget *parent = nullptr);
	void setState(const State &state);

	// The words, for a kind (the live card names the link the same way).
	static QString linkName(StreamLink kind);

signals:
	// Undo: no link at Start. Try again: make it again. Choose: the CC
	// picker, where the link is chosen.
	void undo();
	void retry();
	void choose();

private:
	ElidedLabel *status;
	QToolButton *undoButton, *retryButton, *chooseButton;
	LinkLine *link;
};

} // namespace ui
