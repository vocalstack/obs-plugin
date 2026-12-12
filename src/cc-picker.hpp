#pragma once

#include "caption-plan.hpp"

#include <QList>
#include <QString>

#include <functional>

class QDialog;
class QWidget;

namespace ui {

// A language the CC picker offers: its name, code and flag.
struct CcPickerLanguage {
	QString name, code, flag;
};

// A broadcast the link can be: its id, name and link (empty when none).
struct CcPickerBroadcast {
	QString id, name, url;
};

// What the CC picker opens with.
struct CcPickerSetup {
	// Every language, in the order shown (by name).
	QList<CcPickerLanguage> languages;
	CcChoice choice;
	// Opened from the Link row: the grid starts choosing the link's
	// languages, not the CC button's.
	bool forLink = false;
	// The spoken language (empty: Auto detect) and its name, for As spoken.
	QString spoken, spokenName;
	// How viewers get the languages on a link: this stream's link (the
	// player with Audio + video, captions to read with audio only) or one
	// of the broadcasts.
	LinkPick link;
	bool sendVideo = true;
	QList<CcPickerBroadcast> broadcasts;
};

// What Done gives: the choice, the link with it, and whether "New
// broadcast…" closed the picker (the dock opens its editor next).
struct CcPickerResult {
	CcChoice choice;
	LinkPick link;
	bool newBroadcast = false;
};

// "Caption languages": a modal over `over` (the OBS window) with every language
// at once, in a grid sized to the window, to tick for the stream (click,
// or Space), for the CC button (one) or the link (any), as a switch over the
// grid says: neither choice touches the other. Above it the CC button's:
// Off, As spoken, or one of those ticked that CC can show. A footer says
// what goes where and, when anything goes on a link, asks how viewers get
// it: this stream's link or a broadcast. Done calls `done` with all of it;
// Cancel, Esc, ✕ or a click on the dimmed backdrop leave it as it was.
// Styled after `from` (the dock); its (i) opens How captions work.
// Deletes itself.
QDialog *showCcPicker(QWidget *from, QWidget *over, const CcPickerSetup &setup,
		      const std::function<void(const CcPickerResult &)> &done);

} // namespace ui
