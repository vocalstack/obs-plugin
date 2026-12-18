#pragma once

// The meter's ballistics and its "no sound" rule, apart from any audio so
// it can be tested (tests/meter-test.cpp). Fed one reading (the loudest
// sample since the last one, in dBFS, floored at FLOOR_DB) every `stepMs`.
struct MeterLogic {
	static constexpr double FLOOR_DB = -60.0;
	// Under this for FLAT_AFTER_MS in a row: flat. Any reading over
	// SOUND_DB ends it at once.
	static constexpr double FLAT_DB = -60.0, SOUND_DB = -50.0;
	static constexpr int FLAT_AFTER_MS = 5000, PEAK_HOLD_MS = 1000;
	static constexpr double FALL_DB_PER_S = 20.0;

	double shown = FLOOR_DB, held = FLOOR_DB;
	bool flat = false;
	int quietMs = 0, heldMs = 0;

	void reset() { *this = MeterLogic(); }

	// One reading; true when `flat` changed.
	bool step(double db, int stepMs)
	{
		const double fall = FALL_DB_PER_S * stepMs / 1000.0;
		// Fast up, slow down.
		shown = db >= shown ? db : (db > shown - fall ? db : shown - fall);
		if (db >= held) {
			held = db;
			heldMs = 0;
		} else if ((heldMs += stepMs) > PEAK_HOLD_MS) {
			held = held - fall > shown ? held - fall : shown;
		}
		const bool was = flat;
		if (db > SOUND_DB) {
			flat = false;
			quietMs = 0;
		} else if (db > FLAT_DB) {
			quietMs = 0; // a little sound: not flat, nor back from flat
		} else if ((quietMs += stepMs) >= FLAT_AFTER_MS) {
			flat = true;
		}
		return flat != was;
	}
};
