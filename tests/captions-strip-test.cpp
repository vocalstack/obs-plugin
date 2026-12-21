// The CAPTIONS strip's rows (src/captions-strip.hpp). Run with tests/run.sh.
#include "../src/captions-strip.hpp"

#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

using E = TranslateEvent;
using Src = QList<CaptionsSourceLang>;

// A state, its collection loaded, that has looked at `sources` with
// `choice` chosen.
static TranslateState settled(const QString &choice, const Src &sources)
{
	TranslateState s;
	s.choice = choice;
	s = translate_step(s, sources, choice, E::Loaded).state;
	return translate_step(s, sources, choice, E::Look).state;
}

static void translateShown()
{
	TranslateShown t = translate_shown({}, QString());
	check("no source, nothing chosen: off", t.lang.isEmpty() && !t.mixed && !t.fromSources);
	t = translate_shown({}, "en");
	check("no source: the choice", t.lang == "en" && !t.mixed && !t.fromSources);
	t = translate_shown({"de"}, "en");
	check("one source: its language", t.lang == "de" && !t.mixed && t.fromSources);
	t = translate_shown({"en", "en"}, QString());
	check("sources agree: theirs", t.lang == "en" && !t.mixed && t.fromSources);
	t = translate_shown({"", ""}, "en");
	check("sources as spoken: off", t.lang.isEmpty() && t.fromSources);
	t = translate_shown({"en", "fr"}, "en");
	check("sources differ: mixed", t.mixed && !t.fromSources);
	t = translate_shown({"en", ""}, "en");
	check("one translated, one as spoken: mixed", t.mixed);
}

static void refusals()
{
	// Bug 1: a refusal for another feed (the CC button's) isn't Translate's.
	TranslateState s = settled("fr", {{"fr"}});
	TranslateStep r = translate_step(s, {{"fr"}}, "fr", E::Refused, "de");
	check("refused, another language (CC's): not recorded", r.state.refused.isEmpty());
	r = translate_step(s, {{"fr"}}, "fr", E::Refused, "fr");
	check("refused, Translate's language: recorded", r.state.refused == "fr");
	check("refused: the choice stays", r.state.choice == "fr" && !r.ask && !r.setSources);
	TranslateState mixed = settled("fr", {{"fr"}, {"de"}});
	r = translate_step(mixed, {{"fr"}, {"de"}}, "fr", E::Refused, "fr");
	check("refused while Mixed: not recorded", r.state.refused.isEmpty());
	r = translate_step(s, {{"fr"}}, "fr", E::Refused, QString());
	check("refused as spoken: nothing", r.state.refused.isEmpty());
	TranslateState none = settled("fr", {});
	r = translate_step(none, {}, "fr", E::Refused, "fr");
	check("no source, the preview's refusal: recorded", r.state.refused == "fr");

	// Bug 1: Starting asks for the choice now, never a stale refusal.
	TranslateState refused = translate_step(s, {{"fr"}}, "fr", E::Refused, "fr").state;
	refused = translate_step(refused, {{"es"}}, "", E::Look).state; // changed in Properties
	check("source changed in Properties while refused: taken, refusal gone",
	      refused.choice == "es" && refused.refused.isEmpty());
	r = translate_step(refused, {{"es"}}, "", E::Starting);
	check("Starting: the choice asked for", r.ask && r.state.choice == "es" && r.state.refused.isEmpty());
	TranslateState stillRefused = translate_step(s, {{"fr"}}, "fr", E::Refused, "fr").state;
	r = translate_step(stillRefused, {{"fr"}}, "", E::Starting);
	check("Starting after a refusal: asked again, refusal cleared", r.ask && r.state.choice == "fr" &&
										  r.state.refused.isEmpty());
	r = translate_step(s, {{"fr"}}, "fr", E::Starting);
	check("Starting, already asked: nothing to ask", !r.ask);

	// Bug 2: the refusal doesn't stop the sources syncing.
	r = translate_step(stillRefused, {{"fr"}}, "", E::Look);
	check("refused, sources unchanged: the choice and the refusal stay",
	      r.state.choice == "fr" && r.state.refused == "fr" && !r.ask && !r.setSources);
	check("refused: shown as spoken", translate_refusal_shown(r.state, translate_shown({"fr"}, "fr")));
	r = translate_step(stillRefused, {{"fr"}}, "", E::Stopped);
	check("Stop: the refusal gone, the choice asked for again", r.state.refused.isEmpty() && r.ask);
	r = translate_step(stillRefused, {{"fr"}}, "", E::Pick, "it");
	check("another pick: refusal gone, sources set, asked",
	      r.state.refused.isEmpty() && r.state.choice == "it" && r.setSources && r.ask);
	r = translate_step(stillRefused, {{"fr"}}, "", E::Pick, "fr");
	check("the same picked again: asked again", r.state.refused.isEmpty() && r.ask);
}

static void sources()
{
	// Bug 3: a new source takes Translate; sources don't overwrite it.
	TranslateState s = settled("fr", {});
	TranslateStep r = translate_step(s, {{QString(), false}}, "fr", E::Look);
	check("a source from Add Source (never set): takes the choice", r.fillUnset && r.state.choice == "fr");
	check("  and the choice isn't reset", !r.choiceChanged && !r.ask);
	r = translate_step(r.state, {{"fr"}}, "fr", E::Look);
	check("  next look: settled", !r.fillUnset && !r.choiceChanged);
	s = settled("fr", {{"fr"}});
	r = translate_step(s, {{"fr"}, {QString(), false}}, "fr", E::Look);
	check("a second, never set: takes the choice", r.fillUnset && r.state.choice == "fr");
	r = translate_step(s, {{"de"}}, "fr", E::Look);
	check("a source changed in Properties: Translate follows", r.state.choice == "de" && r.ask && r.choiceChanged);
	r = translate_step(s, {{""}}, "fr", E::Look);
	check("a source set to as spoken: Translate off", r.state.choice.isEmpty() && r.choiceChanged);
	r = translate_step(s, {{"fr"}, {"de"}}, "fr", E::Look);
	check("sources that disagree: the choice stays", r.state.choice == "fr" && !r.ask);
	r = translate_step(s, {}, "fr", E::Look);
	check("the last source removed: the choice stays", r.state.choice == "fr" && !r.ask);
	// Scene collections.
	TranslateState switching = translate_step(s, {{"fr"}}, "fr", E::Loading).state;
	r = translate_step(switching, {{"es"}, {QString(), false}}, "fr", E::Look);
	check("another collection loading, a source never set: not filled", !r.fillUnset && !r.keepUnset);
	r = translate_step(switching, {{"es"}, {QString(), false}}, "fr", E::Loaded);
	check("another collection: its source never set kept as spoken, not given another's language",
	      r.keepUnset && !r.fillUnset && !r.setSources);
	check("  the other set to es: Mixed, the choice stays", r.state.choice == "fr" && !r.ask &&
									    r.state.sources == QStringList({"", "es"}));
	r = translate_step(r.state, {{"es"}, {""}}, "fr", E::Look);
	check("  next look (now set as spoken): settled", !r.fillUnset && !r.keepUnset && !r.choiceChanged);
	r = translate_step(r.state, {{"es"}, {""}, {QString(), false}}, "fr", E::Look);
	check("  a source added after: takes the choice", r.fillUnset && r.state.choice == "fr");
	r = translate_step(switching, {{QString(), false}, {QString(), false}}, "fr", E::Loaded);
	check("another collection, sources never set: kept as spoken, Translate off",
	      r.keepUnset && !r.fillUnset && r.state.choice.isEmpty() && r.ask);
	switching = translate_step(s, {{"fr"}}, "fr", E::Loading).state;
	r = translate_step(switching, {{"ja"}, {"ja"}}, "fr", E::Loaded);
	check("another collection, sources set otherwise: theirs", r.state.choice == "ja" && !r.keepUnset);

	// Upgrade from 1.2.18, whose Add to scene set no language: the
	// sources the collection brings show as spoken and keep it.
	TranslateState fresh;
	fresh.choice = "fr";
	r = translate_step(fresh, {}, "fr", E::Look); // the dock, before OBS loads the collection
	r = translate_step(r.state, {{"es"}, {QString(), false}}, "fr", E::Look);
	check("upgrade, before loading ends: nothing filled", !r.fillUnset && !r.keepUnset);
	r = translate_step(r.state, {{"es"}, {QString(), false}}, "fr", E::Loaded);
	check("upgrade: the untouched source kept as spoken, not given es or fr", r.keepUnset && !r.fillUnset &&
											    !r.setSources);
	check("  sources disagree: the choice stays", r.state.choice == "fr");
	check("  shown as Mixed", translate_shown(translate_source_langs({{"es"}, {QString(), false}}, r.state),
						 r.state.choice)
					  .mixed);
	r = translate_step(fresh, {{QString(), false}}, "fr", E::Loaded);
	check("upgrade, one untouched source: kept as spoken, Translate shows it",
	      r.keepUnset && !r.fillUnset && r.state.choice.isEmpty());
	r = translate_step(fresh, {{"de"}}, "fr", E::Loaded);
	check("loaded, every source set: nothing to keep", !r.keepUnset && r.state.choice == "de");
	TranslateState start;
	start.choice = "fr";
	r = translate_step(start, {{"de"}}, "fr", E::Look);
	check("first look, a source set otherwise: theirs", r.state.choice == "de");
	r = translate_step(start, {}, "fr", E::Look);
	check("first look, no source: the saved choice", r.state.choice == "fr" && !r.ask);
	r = translate_step(r.state, {}, "fr", E::Loaded);
	r = translate_step(r.state, {{QString(), false}}, "fr", E::Look);
	check("loaded, then a source from Add Source: takes the choice", r.fillUnset && r.state.choice == "fr");
	r = translate_step(s, {{"fr"}, {"fr"}}, "fr", E::Pick, "de");
	check("a pick: every source set", r.setSources && r.state.choice == "de" &&
						 r.state.sources == QStringList({"de", "de"}));
	r = translate_step(r.state, {{"de"}, {"de"}}, "de", E::Look);
	check("  next look: settled", !r.choiceChanged && !r.fillUnset);
}

static void ccFollow()
{
	check("CC on Translate's language: follows", cc_follows_translate(false, "fr", "fr", "de"));
	check("CC to Off with Translate: follows", cc_follows_translate(false, "fr", "fr", ""));
	check("CC Off: stays", !cc_follows_translate(true, "off", "fr", "de"));
	check("CC as spoken, Translate was off: stays", !cc_follows_translate(false, "", "", "de"));
	check("CC as spoken, Translate was a language: stays", !cc_follows_translate(false, "", "fr", "de"));
	check("CC on another language: stays", !cc_follows_translate(false, "es", "fr", "de"));
	check("the same picked again: nothing", !cc_follows_translate(false, "fr", "fr", "fr"));
}

static void onVideo()
{
	using A = OnVideoView::Action;
	using N = OnVideoView::Note;
	OnVideoIn in;
	OnVideoView v = on_video_view(in);
	check("idle, missing: Add, no warning", v.action == A::Add && !v.warn && v.note == N::None);
	in.inProgram = true;
	in.running = true;
	v = on_video_view(in);
	check("live, in scene: In scene", v.action == A::InScene && !v.warn && v.note == N::None);
	in = OnVideoIn{};
	in.running = true;
	in.missingWarn = true;
	v = on_video_view(in);
	check("live, missing past the grace: not on your video yet", v.warn && v.note == N::NotOnVideo);
	in.wasOnVideo = true;
	v = on_video_view(in);
	check("on the video before: not on this scene", v.warn && v.note == N::NotOnScene);
	in.running = false;
	v = on_video_view(in);
	check("idle again: no warning", !v.warn && v.note == N::None);
	in = OnVideoIn{};
	in.hiddenInProgram = true;
	in.studio = true;
	v = on_video_view(in);
	check("hidden: Show, before studio mode's Add to Program", v.action == A::Show);
	in.hiddenInProgram = false;
	v = on_video_view(in);
	check("studio mode: Add to Program", v.action == A::AddToProgram);
	in.addFailed = true;
	in.running = true;
	in.missingWarn = true;
	v = on_video_view(in);
	check("no scene: its note before the warning's", v.warn && v.note == N::NoScene);
	in.inProgram = true;
	v = on_video_view(in);
	check("in scene after all: no note", v.note == N::None && v.action == A::InScene);

	// The grace, in real time.
	OnVideoWatch w;
	w.update(true, false, 1000);
	check("Start, missing: no warning at once", !w.warn(1000));
	check("  2.9 s: none yet", !w.warn(3900));
	check("  3 s: warning", w.warn(4000));
	w = OnVideoWatch{};
	w.update(true, false, 1000);
	w.caption(false);
	check("the session's first caption, nowhere to show: warning at once", w.warn(1100));
	w.update(true, true, 2000);
	check("on the video: no warning", !w.warn(2000) && w.wasOnVideo);
	w.update(true, false, 5000);
	check("a scene without them: grace again", !w.warn(5000) && !w.warn(7900));
	w.caption(false);
	check("  a later caption doesn't skip it", !w.warn(7900));
	check("  3 s on: warning", w.warn(8000));
	w.update(true, false, 9000);
	check("  still missing: since the scene change", w.warn(9000));
	w = OnVideoWatch{};
	w.update(true, true, 0);
	w.caption(true);
	w.update(true, false, 100);
	w.caption(false);
	check("first caption on the video, then a scene without: grace", !w.warn(200));
	w.update(false, false, 10000);
	check("Stop: nothing, and forgotten", !w.warn(10000) && !w.wasOnVideo && !w.captionYet);
	w.caption(false);
	check("idle captions: nothing", !w.captionYet);
}

int main()
{
	translateShown();
	refusals();
	sources();
	ccFollow();
	onVideo();
	if (failures)
		std::printf("%d failed\n", failures);
	return failures ? 1 : 0;
}
