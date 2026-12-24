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

// Whether captions start and stop with OBS's stream or recording: the mode
// (settings.followObs), and only once captions were started by hand on this
// install (settings.startedByHand). Until then nothing starts by itself: a
// new install's first captions are the ones the person asked for, never a
// surprise on air. The panel is the manual one meanwhile, and the switch is
// not offered (it would say what does not happen yet).
bool follows(bool mode, bool startedByHand);

// `follow`: follows() above. `obsBusy`: OBS streams or records.
// `blocked`: this version may not start (unsupported).
View view(bool follow, Phase phase, bool obsBusy, bool blocked);

// The time since going live: 0:07, 12:34, 1:02:03.
std::string clock(long long secs);

} // namespace startview
