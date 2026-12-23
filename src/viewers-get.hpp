#pragma once

#include <QList>
#include <QPair>
#include <QString>

// The line under Start: what viewers get, or will get once captions run,
// by each route that is on (on video, closed captions, the viewer link).
// Pure wording, from the facts the dock has (tests/viewers-get-test.cpp);
// ViewersLine draws it.

struct ViewersGetIn {
	// Captions run: "Viewers get". Before that: "Viewers will get".
	bool running = false;
	// A VocalStack Captions source shows in the program scene.
	bool onVideo = false;
	// Closed captions are on, in `ccLanguage` (its name, as it is to be
	// said). `streaming`: OBS streams, the only place they go. `ccDropping`:
	// most of the letters sent lately were dropped (StreamCaptions::dropping).
	bool cc = false;
	QString ccLanguage;
	bool streaming = false;
	bool ccDropping = false;
	// There is a viewer link (before captions run: there will be), with
	// `linkLanguages` languages chosen for it; none chosen is a broadcast's
	// page, where viewers pick any. `linkLanguage`: the name of the only one.
	bool link = false;
	int linkLanguages = 0;
	QString linkLanguage;
	// With no route on: what the strip's On video button does now, which
	// the line's first link does too (src/captions-strip.hpp OnVideoView).
	enum class Scene { Add, AddToProgram, Show };
	Scene scene = Scene::Add;
};

struct ViewersGetForm {
	// "Viewers get: on video · closed captions (English)", or, with no
	// route on, "Viewers get no captions yet."
	QString text;
	// With no route on, after the text: what turns each route on, as
	// (which, its words). Which: "scene", "cc" or "link".
	QList<QPair<QString, QString>> links;
};

struct ViewersGet {
	// No route is on: the forms have links. `warn`: and captions run, so
	// they are being made for nobody.
	bool none = false;
	bool warn = false;
	// The line from its fullest wording to its shortest, each shorter than
	// the one before: a narrow dock shows the first that fits in two lines,
	// and says the fullest on hover.
	QList<ViewersGetForm> forms;
};

ViewersGet viewers_get(const ViewersGetIn &in);
