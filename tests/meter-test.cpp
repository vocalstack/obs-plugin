// The audio meter's "no sound" rule and ballistics (src/meter-logic.hpp).
// Run with tests/run.sh.
#include "../src/meter-logic.hpp"

#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

// `ms` of the same reading, 50 ms apart; true if flat changed on the way.
static bool feed(MeterLogic &m, double db, int ms)
{
	bool changed = false;
	for (int t = 0; t < ms; t += 50)
		changed = m.step(db, 50) || changed;
	return changed;
}

int main()
{
	MeterLogic m;
	// Silence reads as the floor: 5 s of it is flat.
	feed(m, MeterLogic::FLOOR_DB, 4950);
	check("4.95 s of silence: not flat yet", !m.flat);
	check("5 s of silence: flat", feed(m, MeterLogic::FLOOR_DB, 50) && m.flat);
	check("stays flat", !feed(m, MeterLogic::FLOOR_DB, 2000) && m.flat);
	// A whisper between -60 and -50 neither ends it nor counts as silence.
	feed(m, -55.0, 1000);
	check("a whisper does not end flat", m.flat);
	// Sound over -50 ends it at once.
	check("sound ends flat at once", m.step(-20.0, 50) && !m.flat);
	check("the level jumps up", m.shown == -20.0 && m.held == -20.0);
	// Silence again: falls ~20 dB/s, the peak holds a second first.
	feed(m, MeterLogic::FLOOR_DB, 500);
	check("after 0.5 s the level fell ~10 dB", m.shown > -31.0 && m.shown < -29.0);
	check("the peak still holds", m.held == -20.0);
	feed(m, MeterLogic::FLOOR_DB, 1000);
	check("after 1.5 s the peak falls too", m.held < -20.0 && m.held >= m.shown);
	// A whisper keeps it from going flat.
	m.reset();
	for (int i = 0; i < 20; i++) {
		feed(m, MeterLogic::FLOOR_DB, 4000);
		m.step(-55.0, 50);
	}
	check("4 s silences between whispers: never flat", !m.flat);
	m.reset();
	check("reset: not flat, at the floor", !m.flat && m.shown == MeterLogic::FLOOR_DB);
	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
