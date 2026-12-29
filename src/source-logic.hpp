#pragma once

#include <obs.h>

#include <cstdint>
#include <string>
#include <vector>

// The scene sources' logic that needs only libobs, so it can be tested
// alone (tests/run.sh).

// Whether `scene` (a scene source) shows a "VocalStack Captions" source:
// a visible item of it, in the scene, a visible group or a visible nested
// scene, at any depth up to 8.
bool scene_shows_captions(obs_source_t *scene);
// The same, hidden items, groups and nested scenes included: whether it
// is in `scene` at all, shown or not.
bool scene_holds_captions(obs_source_t *scene);
// The first VocalStack Captions item in `scene` (as scene_holds_captions
// walks) shown: its eye on, and the eyes of the groups and nested-scene
// items it is inside. False when there is none.
bool show_captions_in_scene(obs_source_t *scene);
// A scene item by where it is: its id in the scene or group that holds it,
// and that one's source by its UUID. It names an item once the walk that
// found it is over, without holding it.
struct SceneItemRef {
	std::string holder;
	int64_t id = 0;
	bool operator==(const SceneItemRef &o) const { return id == o.id && holder == o.holder; }
};
// Every VocalStack Captions item `scene` shows (as scene_shows_captions
// walks) hidden: its eye off, where it is. The source, its place and its
// look stay. False when the scene showed none. `hidden`, when given, gets
// each one hidden, for show_caption_items_in_scene to show the same ones
// again: one whose eye was off already is not among them.
bool hide_captions_in_scene(obs_source_t *scene, std::vector<SceneItemRef> *hidden = nullptr);
// Those of `items` that are VocalStack Captions items still in `scene`, at
// any depth, shown again, each with the groups and nested-scene items it
// is inside. How many were: 0 when none of them is there any more.
int show_caption_items_in_scene(obs_source_t *scene, const std::vector<SceneItemRef> &items);
// That item's source, shown or not: a reference of its own, taken while
// the scene was walked, for the caller to release (an item may leave the
// scene the moment the walk is over). Null when the scene has none.
obs_source_t *captions_source_in_scene(obs_source_t *scene);
// The same two for a "VocalStack Broadcast Link" source: whether `scene`
// shows one, and a hidden one shown where it is.
bool scene_shows_link(obs_source_t *scene);
bool show_link_in_scene(obs_source_t *scene);
// Every link card the scene shows, hidden where it is: its place, its size and
// the source stay. False when it showed none.
bool hide_link_in_scene(obs_source_t *scene);

// A VocalStack Captions source's settings from before 1.2.5, when the labels
// were a checkbox ("speakers", default on): one the user set keeps its
// choice (on: "all"; off: "off") as "speaker_labels"; one never touched
// gets the new default.
void migrate_speaker_labels(obs_data_t *settings);

// A VocalStack Captions source's "Hide after silence" (seconds; 0: the
// caption stays until the next one): how long its caption stays after the
// last words, in milliseconds, 0 for never hidden. A source from before
// the setting has the default, the 8 s every caption had then.
constexpr int CAPTION_HIDE_AFTER_S = 8, CAPTION_HIDE_AFTER_MAX_S = 15;
int caption_hide_after_ms(obs_data_t *settings);
// Whether a source that hides its caption after `hideAfterMs` (0: never)
// still shows it once the captions' feed has let it go, 8 s after the last
// words: only then does it follow a caption written again or taken back
// after that. At the default, and under it, the caption is gone by then.
bool caption_outlasts_silence(int hideAfterMs);

// A VocalStack Captions source that On video's switch makes, sized to the
// canvas: two thirds of its width where it is wider than tall, nine tenths
// where it is square or upright (a phone's video); letters a 22.5th of its
// shorter side. 1920 × 1080 gives 1280 and 48 px, the source's defaults.
struct CaptionsFit {
	int width = 1280;
	int fontSize = 48;
};
CaptionsFit captions_fit(uint32_t canvasW, uint32_t canvasH);
// The height a Captions source has until it is first painted, for the
// scene to place it by: 160 at 48 px.
int captions_height_hint(int fontSize);

// Where a new scene item goes (its top left corner), in whole pixels.
struct ScenePos {
	float x = 0, y = 0;
};
// Captions, `w` by `h`: centred, a twentieth of the height above the
// bottom edge; on an upright canvas centred two thirds of the way down,
// as the platforms' own controls cover the bottom of vertical video.
ScenePos captions_position(uint32_t canvasW, uint32_t canvasH, uint32_t w, uint32_t h);
// The Broadcast Link card: the top right corner, a twentieth of the
// shorter side in from both edges.
ScenePos link_position(uint32_t canvasW, uint32_t canvasH, uint32_t w, uint32_t h);
