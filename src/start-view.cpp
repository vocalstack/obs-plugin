#include "start-view.hpp"

#include <cstdio>

namespace startview {

bool follows(bool mode, bool startedByHand)
{
	return mode && startedByHand;
}

View view(bool follow, Phase phase, bool obsBusy, bool blocked)
{
	View v;
	switch (phase) {
	case Phase::Idle:
		v.startEnabled = !blocked;
		// Blocked: no promise that OBS will start it; the reason shows under it.
		if (!follow || blocked) {
			v.stage = Stage::StartButton;
		} else if (obsBusy) {
			// Following, but OBS is already on (a stop by hand, a failure):
			// only Start starts it now.
			v.stage = Stage::StartButton;
			v.obsAlreadyOn = true;
		} else {
			v.stage = Stage::Waiting;
		}
		break;
	case Phase::Starting:
	case Phase::Live:
		v.stage = phase == Phase::Starting ? Stage::Connecting : Stage::Live;
		v.startEnabled = false;
		v.stopEnabled = true;
		break;
	case Phase::Stopping:
		v.stage = Stage::Stopping;
		v.startEnabled = false;
		break;
	}
	return v;
}

std::string clock(long long secs)
{
	if (secs < 0)
		secs = 0;
	char out[32];
	if (secs < 3600)
		std::snprintf(out, sizeof out, "%lld:%02lld", secs / 60, secs % 60);
	else
		std::snprintf(out, sizeof out, "%lld:%02lld:%02lld", secs / 3600, (secs / 60) % 60, secs % 60);
	return out;
}

} // namespace startview
