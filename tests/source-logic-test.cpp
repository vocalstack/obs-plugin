// scene_shows_captions against the real libobs: nested scenes, groups and
// hidden items; the Broadcast Link source in a scene; the captions
// source's settings (speaker names from before 1.2.5, Hide after silence);
// and a new source's size and place on each canvas. Run with tests/run.sh
// (macOS, OBS.app installed).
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

// Whether the captions source `scene` gives is `want` (null: none), and
// that what it gives is a reference of its own, which is released here.
static bool gives(obs_source_t *scene, obs_source_t *want)
{
	obs_source_t *got = captions_source_in_scene(scene);
	const bool same = got == want;
	obs_source_release(got);
	return same;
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
	obs_source_info linkInfo = info;
	linkInfo.id = "vocalstack_broadcast_link";
	obs_register_source(&linkInfo);

	obs_scene_t *main = obs_scene_create("Main");
	obs_source_t *mainSrc = obs_scene_get_source(main);
	check("empty scene", scene_shows_captions(mainSrc), false);
	check("null scene", scene_shows_captions(nullptr), false);

	obs_source_t *cap = captions("Captions");
	check("the stand-in source registered", cap && obs_source_get_type(cap) == OBS_SOURCE_TYPE_INPUT &&
						      obs_source_get_width(cap) == 100, true);
	obs_sceneitem_t *item = obs_scene_add(main, cap);
	check("captions in the scene", scene_shows_captions(mainSrc), true);
	check("  its source, for Properties", gives(mainSrc, cap), true);
	obs_sceneitem_set_visible(item, false);
	check("captions hidden", scene_shows_captions(mainSrc), false);
	check("captions hidden, still held", scene_holds_captions(mainSrc), true);
	check("  its source, hidden too", gives(mainSrc, cap), true);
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
	// Hidden again where it is: its own eye off, its group's left on.
	check("hide: the item in its group", hide_captions_in_scene(mainSrc), true);
	check("  hidden, still held, its group's eye on",
	      !scene_shows_captions(mainSrc) && scene_holds_captions(mainSrc) && obs_sceneitem_visible(group) &&
		      !obs_sceneitem_visible(inGroup),
	      true);
	check("hide, none shown", hide_captions_in_scene(mainSrc), false);
	check("  and shown again", show_captions_in_scene(mainSrc) && scene_shows_captions(mainSrc), true);
	{
		// Two of them shown: both hidden.
		obs_sceneitem_t *second = obs_scene_add(main, cap);
		check("hide: every one shown",
		      hide_captions_in_scene(mainSrc) && !scene_shows_captions(mainSrc) && !obs_sceneitem_visible(second) &&
			      !obs_sceneitem_visible(inGroup),
		      true);
		obs_sceneitem_remove(second);
	}
	{
		// Two of them, one hidden by the person: the switch hides the other, and shows that one again, not both.
		obs_sceneitem_set_visible(inGroup, true);
		obs_sceneitem_t *own = obs_scene_add(main, cap);
		obs_sceneitem_set_visible(own, false);
		std::vector<SceneItemRef> hidden;
		check("hide, told which", hide_captions_in_scene(mainSrc, &hidden) && hidden.size() == 1, true);
		check("  the one in its group, by the group that holds it",
		      !hidden.empty() && hidden[0].id == obs_sceneitem_get_id(inGroup) && !hidden[0].holder.empty(), true);
		check("show again: the one the switch hid", show_caption_items_in_scene(mainSrc, hidden) == 1, true);
		check("  shown, the one the person hid left hidden",
		      scene_shows_captions(mainSrc) && obs_sceneitem_visible(inGroup) && !obs_sceneitem_visible(own), true);
		// Both shown, both hidden by the switch, both back.
		obs_sceneitem_set_visible(own, true);
		hidden.clear();
		check("hide two, told both", hide_captions_in_scene(mainSrc, &hidden) && hidden.size() == 2, true);
		check("show again: both", show_caption_items_in_scene(mainSrc, hidden) == 2, true);
		check("  both shown", obs_sceneitem_visible(inGroup) && obs_sceneitem_visible(own), true);
		// Its group hidden since: shown with the group around it.
		hidden.clear();
		hide_captions_in_scene(mainSrc, &hidden);
		obs_sceneitem_set_visible(group, false);
		check("show again, its group hidden since: the group too",
		      show_caption_items_in_scene(mainSrc, hidden) == 2 && obs_sceneitem_visible(group) && obs_sceneitem_visible(inGroup), true);
		// One of them removed since: the other still comes back; none left of them: nothing.
		hidden.clear();
		hide_captions_in_scene(mainSrc, &hidden);
		obs_sceneitem_remove(own);
		check("show again, one removed since: the other", show_caption_items_in_scene(mainSrc, hidden) == 1, true);
		check("show again, none remembered", show_caption_items_in_scene(mainSrc, {}) == 0, true);
		std::vector<SceneItemRef> gone{SceneItemRef{"no-such-scene", 12345}};
		check("show again, remembered ones all gone: none", show_caption_items_in_scene(mainSrc, gone) == 0, true);
		check("show again, a null scene", show_caption_items_in_scene(nullptr, hidden) == 0, true);
	}
	check("hide, a null scene", hide_captions_in_scene(nullptr), false);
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

	// The Broadcast Link source: its own id, apart from the captions.
	{
		obs_scene_t *qrScene = obs_scene_create("QR");
		obs_source_t *qrSrc = obs_scene_get_source(qrScene);
		check("no captions source in an empty scene", gives(qrSrc, nullptr), true);
		obs_sceneitem_t *capItem = obs_scene_add(qrScene, cap);
		check("captions are not the link", scene_shows_link(qrSrc), false);
		obs_source_t *link = obs_source_create("vocalstack_broadcast_link", "Link", nullptr, nullptr);
		obs_sceneitem_t *linkItem = obs_scene_add(qrScene, link);
		check("link in the scene", scene_shows_link(qrSrc), true);
		check("  and not taken for captions", gives(qrSrc, cap), true);
		obs_sceneitem_set_visible(linkItem, false);
		check("link hidden", scene_shows_link(qrSrc), false);
		check("show: the hidden link", show_link_in_scene(qrSrc) && scene_shows_link(qrSrc), true);
		check("hide: the link", hide_link_in_scene(qrSrc) && !scene_shows_link(qrSrc), true);
		check("hide, no link shown", hide_link_in_scene(qrSrc), false);
		check("  and shown again", show_link_in_scene(qrSrc) && scene_shows_link(qrSrc), true);
		obs_sceneitem_remove(linkItem);
		check("show, no link in the scene", show_link_in_scene(qrSrc), false);
		obs_sceneitem_remove(capItem);
		check("no captions source left", gives(qrSrc, nullptr), true);
	}

	// The source a scene gives is held by the reference given with it: it
	// outlives its item and whoever made it.
	{
		obs_scene_t *held = obs_scene_create("Held");
		obs_source_t *second = captions("Second");
		obs_weak_source_t *weak = obs_source_get_weak_source(second);
		obs_sceneitem_t *secondItem = obs_scene_add(held, second);
		obs_source_t *got = captions_source_in_scene(obs_scene_get_source(held));
		const bool same = got == second;
		obs_sceneitem_remove(secondItem);
		obs_source_release(second);
		check("the source given outlives its item", same && !obs_weak_source_expired(weak), true);
		obs_source_release(got);
		check("  and goes once released", obs_weak_source_expired(weak), true);
		obs_weak_source_release(weak);
		obs_scene_release(held);
	}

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

	// Hide after silence: a source from before the setting keeps the 8 s
	// every caption had; 0 is never hidden.
	struct Hold {
		const char *json;
		int want;
	} holds[] = {{"{}", 8000},
		     {"{\"hide_after\":0}", 0},
		     {"{\"hide_after\":3}", 3000},
		     {"{\"hide_after\":15}", 15000},
		     {"{\"hide_after\":600}", 15000},
		     {"{\"hide_after\":-2}", 0}};
	for (const Hold &h : holds) {
		obs_data_t *d = obs_data_create_from_json(h.json);
		obs_data_set_default_int(d, "hide_after", CAPTION_HIDE_AFTER_S);
		char what[96];
		std::snprintf(what, sizeof what, "hide after %s -> %d ms", h.json, h.want);
		check(what, caption_hide_after_ms(d) == h.want, true);
		obs_data_release(d);
	}
	// Past the 8 s at which the feed lets a caption go, only a source that
	// keeps it longer (or for good) follows what is written again.
	check("outlasts the silence: never hidden", caption_outlasts_silence(0), true);
	check("outlasts the silence: 9 s and 15 s", caption_outlasts_silence(9000) && caption_outlasts_silence(15000), true);
	check("gone by the silence: the default 8 s", caption_outlasts_silence(CAPTION_HIDE_AFTER_S * 1000), false);
	check("gone by the silence: 1 s and 7 s", caption_outlasts_silence(1000) || caption_outlasts_silence(7000), false);

	// A new Captions source on each canvas: its width, its letters, the
	// height it is placed by, and where it goes. 1920 × 1080 is what every
	// source had before sizes followed the canvas.
	struct Canvas {
		uint32_t w, h;
		int width, font, height;
		float x, y;
	} canvases[] = {{1280, 720, 854, 32, 107, 213, 577},
			{1920, 1080, 1280, 48, 160, 320, 866},
			{3840, 2160, 2560, 96, 320, 640, 1732},
			{1080, 1920, 972, 48, 160, 54, 1200},
			{1080, 1080, 972, 48, 160, 54, 866}};
	for (const Canvas &c : canvases) {
		const CaptionsFit fit = captions_fit(c.w, c.h);
		const int height = captions_height_hint(fit.fontSize);
		const ScenePos pos = captions_position(c.w, c.h, uint32_t(fit.width), uint32_t(height));
		char what[160];
		std::snprintf(what, sizeof what, "canvas %ux%u: %d wide, %d px, %d high at %.1f, %.1f", c.w, c.h, fit.width,
			      fit.fontSize, height, pos.x, pos.y);
		check(what, fit.width == c.width && fit.fontSize == c.font && height == c.height && pos.x == c.x && pos.y == c.y,
		      true);
	}
	{
		// No canvas yet: the source's own defaults.
		const CaptionsFit none = captions_fit(0, 0);
		check("no canvas: 1280 wide, 48 px", none.width == 1280 && none.fontSize == 48, true);
		// Odd sizes stay inside what the source's properties allow.
		const CaptionsFit tiny = captions_fit(160, 120), huge = captions_fit(15360, 8640);
		check("a tiny canvas: no narrower than 200, no smaller than 12 px", tiny.width == 200 && tiny.fontSize == 12, true);
		check("a huge canvas: no wider than 7680, no larger than 300 px", huge.width == 7680 && huge.fontSize == 300, true);
		// A source already in the collection keeps its size: placed by it.
		const ScenePos wide = captions_position(1080, 1920, 1280, 148);
		check("an existing 1280 source on an upright canvas: centred, two thirds down", wide.x == -100 && wide.y == 1206,
		      true);
		// The link card, top right.
		const ScenePos card = link_position(1920, 1080, 630, 540), tall = link_position(1080, 1920, 630, 540);
		check("link card on 1920x1080: 54 in from the top right", card.x == 1236 && card.y == 54, true);
		check("link card on 1080x1920: 54 in from the top right", tall.x == 396 && tall.y == 54, true);
	}

	std::printf("%d failure(s)\n", failures);
	std::fflush(stdout);
	// No teardown: the process ends here (obs_shutdown wants every source released).
	std::_Exit(failures ? 1 : 0);
}
