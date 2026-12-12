#pragma once

#include <obs.h>

// The scene sources' logic that needs only libobs, so it can be tested
// alone (tests/run.sh).

// Whether `scene` (a scene source) shows a "VocalStack Captions" source:
// a visible item of it, in the scene, a visible group or a visible nested
// scene, at any depth up to 8.
bool scene_shows_captions(obs_source_t *scene);

// A VocalStack Captions source's settings from before 1.2.5, when the labels
// were a checkbox ("speakers", default on): one the user set keeps its
// choice (on: "all"; off: "off") as "speaker_labels"; one never touched
// gets the new default.
void migrate_speaker_labels(obs_data_t *settings);
