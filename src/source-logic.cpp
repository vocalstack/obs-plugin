#include "source-logic.hpp"

#include <cstring>
#include <vector>

static const char *CAPTIONS_ID = "vocalstack_captions";
static const int MAX_DEPTH = 8;

namespace {
struct SceneWalk {
	bool found = false;
	// Hidden items too: whether it is there at all.
	bool any = false;
	int depth = 0;
	// The items from the scene down to the one walked now, and, once
	// found, down to the captions item.
	std::vector<obs_sceneitem_t *> path, foundPath;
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
	if (id && strcmp(id, CAPTIONS_ID) == 0) {
		w->found = true;
		w->foundPath = w->path;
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

bool scene_shows_captions(obs_source_t *scene)
{
	SceneWalk w;
	walk_scene(obs_scene_from_source(scene), &w);
	return w.found;
}

bool scene_holds_captions(obs_source_t *scene)
{
	SceneWalk w;
	w.any = true;
	walk_scene(obs_scene_from_source(scene), &w);
	return w.found;
}

bool show_captions_in_scene(obs_source_t *scene)
{
	SceneWalk w;
	w.any = true;
	walk_scene(obs_scene_from_source(scene), &w);
	if (!w.found)
		return false;
	for (obs_sceneitem_t *item : w.foundPath)
		if (!obs_sceneitem_visible(item))
			obs_sceneitem_set_visible(item, true);
	return true;
}

void migrate_speaker_labels(obs_data_t *s)
{
	if (!obs_data_has_user_value(s, "speakers"))
		return;
	if (!obs_data_has_user_value(s, "speaker_labels"))
		obs_data_set_string(s, "speaker_labels", obs_data_get_bool(s, "speakers") ? "all" : "off");
	obs_data_erase(s, "speakers");
}
