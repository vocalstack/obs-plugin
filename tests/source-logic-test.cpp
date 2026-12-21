// scene_shows_captions against the real libobs: nested scenes, groups and
// hidden items. Run with tests/run.sh (macOS, OBS.app installed).
#include "../src/source-logic.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <obs.h>

static int failures = 0;
static void check(const char *what, bool got, bool want)
{
	std::printf("%s %s (got %d)\n", got == want ? "ok  " : "FAIL", what, got);
	if (got != want)
		failures++;
}

// A stand-in for the plugin's source: only its id matters here.
static const char *fake_name(void *) { return "VocalStack Captions"; }
static void *fake_create(obs_data_t *, obs_source_t *) { return reinterpret_cast<void *>(1); }
static void fake_destroy(void *) {}
static uint32_t fake_size(void *) { return 100; }

static obs_source_t *captions(const char *name)
{
	return obs_source_create("vocalstack_captions", name, nullptr, nullptr);
}

int main()
{
	if (!obs_startup("en-US", nullptr, nullptr)) {
		std::puts("obs_startup failed");
		return 2;
	}
	obs_source_info info = {};
	info.id = "vocalstack_captions";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO;
	info.get_name = fake_name;
	info.create = fake_create;
	info.destroy = fake_destroy;
	info.get_width = fake_size;
	info.get_height = fake_size;
	obs_register_source(&info);

	obs_scene_t *main = obs_scene_create("Main");
	obs_source_t *mainSrc = obs_scene_get_source(main);
	check("empty scene", scene_shows_captions(mainSrc), false);
	check("null scene", scene_shows_captions(nullptr), false);

	obs_source_t *cap = captions("Captions");
	check("the stand-in source registered", cap && obs_source_get_type(cap) == OBS_SOURCE_TYPE_INPUT &&
						      obs_source_get_width(cap) == 100, true);
	obs_sceneitem_t *item = obs_scene_add(main, cap);
	check("captions in the scene", scene_shows_captions(mainSrc), true);
	obs_sceneitem_set_visible(item, false);
	check("captions hidden", scene_shows_captions(mainSrc), false);
	check("captions hidden, still held", scene_holds_captions(mainSrc), true);
	obs_sceneitem_remove(item);
	check("removed: not held", scene_holds_captions(mainSrc), false);

	// In a group.
	obs_sceneitem_t *group = obs_scene_add_group(main, "Group");
	obs_scene_t *groupScene = obs_sceneitem_group_get_scene(group);
	obs_sceneitem_t *inGroup = obs_scene_add(groupScene, cap);
	check("captions in a group", scene_shows_captions(mainSrc), true);
	obs_sceneitem_set_visible(group, false);
	check("group hidden", scene_shows_captions(mainSrc), false);
	check("group hidden, still held", scene_holds_captions(mainSrc), true);
	obs_sceneitem_set_visible(group, true);
	obs_sceneitem_set_visible(inGroup, false);
	check("hidden inside a group", scene_shows_captions(mainSrc), false);
	obs_sceneitem_set_visible(group, false);
	check("show: the item and its group", show_captions_in_scene(mainSrc), true);
	check("  shown", scene_shows_captions(mainSrc) && obs_sceneitem_visible(group) && obs_sceneitem_visible(inGroup),
	      true);
	{
		int top = 0;
		obs_scene_enum_items(
			main,
			[](obs_scene_t *, obs_sceneitem_t *, void *n) {
				++*static_cast<int *>(n);
				return true;
			},
			&top);
		check("  no second copy added", top == 1, true);
	}
	obs_sceneitem_remove(group);
	check("show, none in the scene", show_captions_in_scene(mainSrc), false);

	// In a nested scene, and a scene nested in that.
	obs_scene_t *inner = obs_scene_create("Inner");
	obs_scene_t *innermost = obs_scene_create("Innermost");
	obs_sceneitem_t *deep = obs_scene_add(innermost, cap);
	obs_sceneitem_t *innermostItem = obs_scene_add(inner, obs_scene_get_source(innermost));
	obs_sceneitem_t *innerItem = obs_scene_add(main, obs_scene_get_source(inner));
	check("captions two scenes deep", scene_shows_captions(mainSrc), true);
	obs_sceneitem_set_visible(innerItem, false);
	check("nested scene hidden", scene_shows_captions(mainSrc), false);
	check("nested scene hidden, still held", scene_holds_captions(mainSrc), true);
	obs_sceneitem_set_visible(innerItem, true);
	obs_sceneitem_set_visible(innermostItem, false);
	check("deeper scene hidden", scene_shows_captions(mainSrc), false);
	obs_sceneitem_set_visible(innermostItem, true);
	obs_sceneitem_set_visible(deep, false);
	check("hidden two scenes deep", scene_shows_captions(mainSrc), false);
	obs_sceneitem_set_visible(innerItem, false);
	check("show, hidden two ways two scenes deep", show_captions_in_scene(mainSrc), true);
	check("  shown, each eye on the way", scene_shows_captions(mainSrc) && obs_sceneitem_visible(innerItem) &&
						   obs_sceneitem_visible(deep),
	      true);
	check("the nested scene itself", scene_shows_captions(obs_scene_get_source(inner)), true);

	// Another source with a different id is not captions.
	obs_sceneitem_remove(innerItem);
	obs_source_t *other = obs_source_create("scene", "Not captions", nullptr, nullptr);
	obs_scene_add(main, other);
	check("other sources only", scene_shows_captions(mainSrc), false);

	// Deeper than 8 scenes: not looked at (and no runaway recursion).
	obs_scene_t *chain[10];
	for (int i = 0; i < 10; i++) {
		char name[16];
		std::snprintf(name, sizeof name, "Chain %d", i);
		chain[i] = obs_scene_create(name);
		if (i)
			obs_scene_add(chain[i - 1], obs_scene_get_source(chain[i]));
	}
	obs_scene_add(chain[9], cap);
	check("captions 10 scenes deep", scene_shows_captions(obs_scene_get_source(chain[0])), false);
	check("captions 7 scenes deep", scene_shows_captions(obs_scene_get_source(chain[3])), true);

	// Speaker labels from before 1.2.5.
	struct Case {
		const char *json, *want;
	} cases[] = {{"{}", "names"},
		     {"{\"speakers\":true}", "all"},
		     {"{\"speakers\":false}", "off"},
		     {"{\"speaker_labels\":\"names\"}", "names"},
		     {"{\"speakers\":false,\"speaker_labels\":\"all\"}", "all"}};
	for (const Case &c : cases) {
		obs_data_t *d = obs_data_create_from_json(c.json);
		obs_data_set_default_string(d, "speaker_labels", "names");
		migrate_speaker_labels(d);
		char what[96];
		std::snprintf(what, sizeof what, "labels %s -> %s", c.json, c.want);
		check(what, strcmp(obs_data_get_string(d, "speaker_labels"), c.want) == 0 && !obs_data_has_user_value(d, "speakers"), true);
		obs_data_release(d);
	}

	std::printf("%d failure(s)\n", failures);
	std::fflush(stdout);
	// No teardown: the process ends here (obs_shutdown wants every source released).
	std::_Exit(failures ? 1 : 0);
}
