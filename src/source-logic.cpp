#include "source-logic.hpp"

#include <cstring>

static const char *CAPTIONS_ID = "vocalstack_captions";
static const int MAX_DEPTH = 8;

namespace {
struct SceneWalk {
	bool found = false;
	int depth = 0;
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
	if (!obs_sceneitem_visible(item))
		return true;
	obs_source_t *src = obs_sceneitem_get_source(item);
	const char *id = obs_source_get_unversioned_id(src);
	if (id && strcmp(id, CAPTIONS_ID) == 0) {
		w->found = true;
		return false;
	}
	if (obs_sceneitem_is_group(item)) {
		if (w->depth < MAX_DEPTH) {
			w->depth++;
			obs_sceneitem_group_enum_items(item, walk_item, w);
			w->depth--;
		}
	} else if (obs_scene_t *nested = obs_scene_from_source(src)) {
		walk_scene(nested, w);
	}
	return !w->found;
}

bool scene_shows_captions(obs_source_t *scene)
{
	SceneWalk w;
	walk_scene(obs_scene_from_source(scene), &w);
	return w.found;
}

void migrate_speaker_labels(obs_data_t *s)
{
	if (!obs_data_has_user_value(s, "speakers"))
		return;
	if (!obs_data_has_user_value(s, "speaker_labels"))
		obs_data_set_string(s, "speaker_labels", obs_data_get_bool(s, "speakers") ? "all" : "off");
	obs_data_erase(s, "speakers");
}
