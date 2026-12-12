// The start panel's states (src/start-view.hpp). Run with tests/run.sh.
#include "../src/start-view.hpp"

#include <cstdio>

using namespace startview;

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

int main()
{
	// By hand: Start, and nothing promised.
	View v = view(false, Phase::Idle, false, false);
	check("manual idle: Start", v.stage == Stage::StartButton && v.startEnabled && !v.stopEnabled);
	check("manual idle: OBS not said to be on", !v.obsAlreadyOn);
	v = view(false, Phase::Idle, true, false);
	check("manual idle while OBS is on: Start, nothing said",
	      v.stage == Stage::StartButton && !v.obsAlreadyOn);

	// With OBS: no button, it waits; Start now stays.
	v = view(true, Phase::Idle, false, false);
	check("follow idle: waiting", v.stage == Stage::Waiting && v.startEnabled);
	check("follow idle: OBS not on", !v.obsAlreadyOn);
	v = view(true, Phase::Idle, true, false);
	check("follow idle while OBS is on: Start", v.stage == Stage::StartButton && v.startEnabled);
	check("follow idle while OBS is on: says so", v.obsAlreadyOn);

	// An unsupported version: Start, disabled, whatever the mode.
	for (bool follow : {false, true})
		for (bool busy : {false, true}) {
			v = view(follow, Phase::Idle, busy, true);
			check("blocked: Start, disabled",
			      v.stage == Stage::StartButton && !v.startEnabled && !v.obsAlreadyOn);
		}

	// Running: Stop can always be reached, in either mode.
	for (bool follow : {false, true})
		for (bool busy : {false, true}) {
			v = view(follow, Phase::Starting, busy, false);
			check("starting: connecting, Stop", v.stage == Stage::Connecting && v.stopEnabled && !v.startEnabled);
			v = view(follow, Phase::Live, busy, false);
			check("live: live, Stop", v.stage == Stage::Live && v.stopEnabled && !v.startEnabled);
			v = view(follow, Phase::Live, busy, true);
			check("live and blocked: Stop still there", v.stopEnabled);
			v = view(follow, Phase::Stopping, busy, false);
			check("stopping: no button", v.stage == Stage::Stopping && !v.stopEnabled && !v.startEnabled);
		}

	check("clock: 0:00", clock(0) == "0:00");
	check("clock: 0:07", clock(7) == "0:07");
	check("clock: 12:34", clock(12 * 60 + 34) == "12:34");
	check("clock: 59:59", clock(3599) == "59:59");
	check("clock: 1:00:00", clock(3600) == "1:00:00");
	check("clock: 1:02:03", clock(3723) == "1:02:03");
	check("clock: negative is 0:00", clock(-5) == "0:00");

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
