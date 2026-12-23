#include "source-logic.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

static const char *CAPTIONS_ID = "vocalstack_captions";
static const char *LINK_ID = "vocalstack_broadcast_link";
static const int MAX_DEPTH = 8;

namespace {
struct SceneWalk {
	// The source looked for, by its id.
	const char *id = CAPTIONS_ID;
	bool found = false;
	// Hidden items too: whether it is there at all.
	bool any = false;
	int depth = 0;
	// The items from the scene down to the one walked now, and, once
	// found, down to the captions item.
	std::vector<obs_sceneitem_t *> path, foundPath;
	// Asked for: a reference to the source found, taken while the walk
	// still holds its item.
	bool takeSource = false;
	obs_source_t *source = nullptr;
};
} // namespace

static bool walk_item(obs_scene_t *, obs_sceneitem_t *item, void *param);

static void walk_scene(obs_scene_t *scene, SceneWalk *w)
{
	if (!scene || w->found || w->depth >= MAX_DEPTH)
		return;
	w->depth++;
	obs_scene_enum_items(scene, walk_item, w);
	w->depth--;
}

// Visible items only: a hidden source, or a hidden group or nested scene
// with captions inside, shows nothing.
static bool walk_item(obs_scene_t *, obs_sceneitem_t *item, void *param)
{
	auto *w = static_cast<SceneWalk *>(param);
	if (!w->any && !obs_sceneitem_visible(item))
		return true;
	obs_source_t *src = obs_sceneitem_get_source(item);
	const char *id = obs_source_get_unversioned_id(src);
	w->path.push_back(item);
	if (id && strcmp(id, w->id) == 0) {
		w->found = true;
		w->foundPath = w->path;
		if (w->takeSource)
			w->source = obs_source_get_ref(src);
	} else if (obs_sceneitem_is_group(item)) {
		if (w->depth < MAX_DEPTH) {
			w->depth++;
			obs_sceneitem_group_enum_items(item, walk_item, w);
			w->depth--;
		}
	} else if (obs_scene_t *nested = obs_scene_from_source(src)) {
		walk_scene(nested, w);
	}
	w->path.pop_back();
	return !w->found;
}

static bool scene_shows(obs_source_t *scene, const char *id)
{
	SceneWalk w;
	w.id = id;
	walk_scene(obs_scene_from_source(scene), &w);
	return w.found;
}

static bool show_in_scene(obs_source_t *scene, const char *id)
{
	SceneWalk w;
	w.id = id;
	w.any = true;
	walk_scene(obs_scene_from_source(scene), &w);
	if (!w.found)
		return false;
	for (obs_sceneitem_t *item : w.foundPath)
		if (!obs_sceneitem_visible(item))
			obs_sceneitem_set_visible(item, true);
	return true;
}

bool scene_shows_captions(obs_source_t *scene)
{
	return scene_shows(scene, CAPTIONS_ID);
}

bool scene_holds_captions(obs_source_t *scene)
{
	SceneWalk w;
	w.any = true;
	walk_scene(obs_scene_from_source(scene), &w);
	return w.found;
}

obs_source_t *captions_source_in_scene(obs_source_t *scene)
{
	SceneWalk w;
	w.any = true;
	w.takeSource = true;
	walk_scene(obs_scene_from_source(scene), &w);
	return w.source;
}

bool show_captions_in_scene(obs_source_t *scene)
{
	return show_in_scene(scene, CAPTIONS_ID);
}

bool scene_shows_link(obs_source_t *scene)
{
	return scene_shows(scene, LINK_ID);
}

bool show_link_in_scene(obs_source_t *scene)
{
	return show_in_scene(scene, LINK_ID);
}

void migrate_speaker_labels(obs_data_t *s)
{
	if (!obs_data_has_user_value(s, "speakers"))
		return;
	if (!obs_data_has_user_value(s, "speaker_labels"))
		obs_data_set_string(s, "speaker_labels", obs_data_get_bool(s, "speakers") ? "all" : "off");
	obs_data_erase(s, "speakers");
}

int caption_hide_after_ms(obs_data_t *s)
{
	const long long secs = obs_data_get_int(s, "hide_after");
	if (secs <= 0)
		return 0;
	return int(secs > CAPTION_HIDE_AFTER_MAX_S ? CAPTION_HIDE_AFTER_MAX_S : secs) * 1000;
}

bool caption_outlasts_silence(int hideAfterMs)
{
	return hideAfterMs <= 0 || hideAfterMs > CAPTION_HIDE_AFTER_S * 1000;
}

// Whole pixels: a box at half a pixel is drawn soft.
static int whole(double v, int low, int high)
{
	return std::clamp(int(std::lround(v)), low, high);
}

CaptionsFit captions_fit(uint32_t canvasW, uint32_t canvasH)
{
	CaptionsFit fit;
	if (!canvasW || !canvasH)
		return fit;
	// An even width, so the box centres on a whole pixel.
	const double share = canvasW > canvasH ? 2.0 / 3.0 : 0.9;
	fit.width = 2 * whole(canvasW * share / 2.0, 100, 3840);
	fit.fontSize = whole(std::min(canvasW, canvasH) / 22.5, 12, 300);
	return fit;
}

int captions_height_hint(int fontSize)
{
	return whole(fontSize * 10.0 / 3.0, 1, 4320);
}

ScenePos captions_position(uint32_t canvasW, uint32_t canvasH, uint32_t w, uint32_t h)
{
	ScenePos pos;
	pos.x = float(std::floor((double(canvasW) - double(w)) / 2.0));
	if (canvasH > canvasW)
		pos.y = float(std::round(double(canvasH) * 2.0 / 3.0 - double(h) / 2.0));
	else
		pos.y = float(std::round(double(canvasH) - double(h) - double(canvasH) / 20.0));
	return pos;
}

ScenePos link_position(uint32_t canvasW, uint32_t canvasH, uint32_t w, uint32_t)
{
	const double inset = std::round(std::min(canvasW, canvasH) / 20.0);
	ScenePos pos;
	pos.x = float(double(canvasW) - double(w) - inset);
	pos.y = float(inset);
	return pos;
}
