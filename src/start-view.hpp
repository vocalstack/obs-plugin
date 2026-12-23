#pragma once

#include <string>

// What the dock's start panel (pinned at its bottom) shows, from how
// captions start (by hand, or with OBS's streaming or recording) and
// where the session is. Pure: the panel draws it, the tests check it.
namespace startview {

enum class Phase { Idle, Starting, Live, Stopping };

// The 40 px row under the mode switch.
enum class Stage {
	StartButton, // the primary "Start captions" pill
	Waiting,     // with OBS, before it streams or records: "Waiting for OBS" and "Start now"
	Connecting,  // starting: amber, and Stop
	Live,        // running: the dot, CAPTIONING, the clock, and Stop
	Stopping,    // a spinner, no button
};

struct View {
	Stage stage = Stage::StartButton;
	bool startEnabled = true; // Start captions, Start now
	bool stopEnabled = false; // Stop in the row
	// With OBS, idle while OBS already streams or records: only Start starts
	// it now, and its tooltip says so.
	bool obsAlreadyOn = false;
};

// `follow`: settings.followObs. `obsBusy`: OBS streams or records.
// `blocked`: this version may not start (unsupported).
View view(bool follow, Phase phase, bool obsBusy, bool blocked);

// The time since going live: 0:07, 12:34, 1:02:03.
std::string clock(long long secs);

} // namespace startview
