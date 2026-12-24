// The CC button's and the link's languages (src/caption-plan.cpp): which language goes to CC,
// which the viewer link has, and the player's address. Run with
// tests/run.sh.
#include "../src/caption-plan.hpp"

#include <QJsonObject>
#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

int main()
{
	auto choice = [](const QString &def, const QStringList &extras = {}) {
		CcChoice c;
		c.ccDefault = def;
		c.extras = extras;
		return c;
	};
	const QString off = QString::fromLatin1(CC_OFF);

	// One language CC shows: CC in it, nothing on the link.
	CaptionPlan p = plan_captions(choice("de"), "en");
	check("German alone: CC in German", p.cc && p.ccLanguage == "de");
	check("German alone: nothing on the link", p.extras.isEmpty() && !p.several && p.cantShow.isEmpty());

	// Off, nothing else: nothing sent, nothing on the link.
	p = plan_captions(CcChoice(), "en");
	check("off: no CC, nothing on the link", !p.cc && p.extras.isEmpty());

	// The default is the one sent, whatever the link has.
	p = plan_captions(choice("fr", {"de"}), "en");
	check("French default, German on the link: CC in French", p.cc && p.ccLanguage == "fr");
	check("French default, German on the link: German on it",
	      p.several && p.extras == QStringList{"de"} && p.cantShow.isEmpty());
	p = plan_captions(choice("de", {"ja", "fr"}), "en");
	check("German default, ja and fr on the link: CC in German; what the link has is nothing CC can't show",
	      p.cc && p.ccLanguage == "de" && p.cantShow.isEmpty() && p.extras == (QStringList{"ja", "fr"}));

	// CC off, languages for the link only.
	p = plan_captions(choice(off, {"ja", "ko"}), "en");
	check("off, ja and ko: no CC, both on the link", !p.cc && p.cantShow.isEmpty() && p.extras == (QStringList{"ja", "ko"}));
	check("off, ja and ko: not several (CC carries none)", !p.several);
	p = plan_captions(choice(off, {"fr"}), "en");
	check("off, French for the link: no CC, French on it", !p.cc && p.extras == QStringList{"fr"});

	// Drops some letters: still CC, noted; a language on the link drops none.
	p = plan_captions(choice("pl"), "en");
	check("Polish: CC in Polish, letters dropped noted", p.cc && p.ccLanguage == "pl" && p.dropsLetters == QStringList{"pl"});
	check("Polish alone: nothing put on the link for it", p.extras.isEmpty());
	p = plan_captions(choice("de", {"pl"}), "en");
	check("Polish on the link: no dropped letters noted", p.dropsLetters.isEmpty());

	// As spoken ("") follows the spoken language.
	p = plan_captions(choice(""), "en");
	check("As spoken, English: CC as spoken", p.cc && p.ccLanguage.isEmpty() && p.extras.isEmpty());
	p = plan_captions(choice(""), "ru");
	check("As spoken, Russian: no CC, Russian is what can't show, nothing put on the link",
	      !p.cc && p.cantShow == QStringList{"ru"} && p.extras.isEmpty());
	p = plan_captions(choice(""), "");
	check("As spoken, Auto detect: CC as spoken", p.cc && p.ccLanguage.isEmpty() && p.extras.isEmpty());
	p = plan_captions(choice("", {"es"}), "zh");
	check("As spoken (Chinese) and Spanish: no CC (the default can't show)", !p.cc && p.cantShow == QStringList{"zh"});
	p = plan_captions(choice("de", {""}), "de");
	check("As spoken among the link's (earlier versions), the same as the default: adds nothing", p.cc && p.extras.isEmpty());

	// One row never changes another: a language may be closed captions' and on the link too.
	p = plan_captions(choice("fr", {"fr", "ja"}), "en");
	check("French for CC and on the link: both", p.cc && p.ccLanguage == "fr" && p.extras == (QStringList{"fr", "ja"}));
	p = plan_captions(choice("fr", {"fr"}), "en");
	check("French for CC, the link's only language: still on the link", p.extras == QStringList{"fr"});

	// Saved and read back: the default first, then the rest.
	check("languages: default first", cc_languages(choice("de", {"ja", "fr"})) == (QStringList{"de", "ja", "fr"}));
	check("languages: off has none of its own", cc_languages(choice(off, {"ja"})) == QStringList{"ja"});
	check("languages: CC's own on the link too is there once", cc_languages(choice("fr", {"fr", "ja"})) == (QStringList{"fr", "ja"}));
	check("read back", cc_choice(true, "de", {"de", "ja", "fr"}) == choice("de", {"ja", "fr"}));
	check("read back: off is nothing", cc_choice(false, "de", {"de", "ja"}).none());
	check("read back: As spoken", cc_choice(true, "", {"", "ja"}) == choice("", {"ja"}));

	// The link's languages, for settings from before they were kept apart.
	check("legacy link: those besides CC's", legacy_link_languages(choice("de", {"ja", "fr"}), false, "en") == (QStringList{"ja", "fr"}));
	check("legacy link: none", legacy_link_languages(choice("de"), true, "en").isEmpty());
	check("legacy link: a link made because As spoken (Russian) could not show: Russian, now chosen for it",
	      legacy_link_languages(choice(""), true, "ru") == QStringList{"ru"});
	check("legacy link: no link was made: nothing added", legacy_link_languages(choice(""), false, "ru").isEmpty());
	check("legacy link: Auto detect: nothing added", legacy_link_languages(choice(""), true, "").isEmpty());
	check("legacy link: CC off: nothing added", legacy_link_languages(choice(off), true, "ru").isEmpty());
	check("legacy link: languages chosen already: left as they are",
	      legacy_link_languages(choice("", {"es"}), true, "ru") == QStringList{"es"});

	// Settings from before the default: the first CC can show.
	check("legacy: first CC can show", legacy_cc_default(true, {"ja", "de", "fr"}, "en") == "de");
	check("legacy: none can: off", legacy_cc_default(true, {"ja", "ko"}, "en") == off);
	check("legacy: off", legacy_cc_default(false, {"de"}, "en") == off);
	check("legacy: As spoken, English", legacy_cc_default(true, {"", "ja"}, "en") == "");
	check("legacy: As spoken, Russian: skipped", legacy_cc_default(true, {"", "es"}, "ru") == "es");

	// Which can be the default.
	check("can default: off, As spoken, German, Polish",
	      cc_can_default(off) && cc_can_default("") && cc_can_default("de") && cc_can_default("pl"));
	check("can't default: Japanese, Arabic", !cc_can_default("ja") && !cc_can_default("ar"));

	const CcChoice c = choice("de", {"ja", "fr"});
	check("chosen: CC's and the link's, not As spoken",
	      c.chosen("de") && c.chosen("ja") && !c.chosen("es") && !c.chosen("") && !c.chosen(off));

	// The CC button's picker: the link left exactly as it is.
	check("CC set: the link stays", cc_set(choice("de", {"ja", "fr"}), "es") == choice("es", {"ja", "fr"}));
	check("CC set to a language on the link: it stays on the link",
	      cc_set(choice("de", {"ja", "fr"}), "fr") == choice("fr", {"ja", "fr"}));
	check("CC set to the link's only language: the link keeps it", cc_set(choice("de", {"fr"}), "fr") == choice("fr", {"fr"}));
	check("CC set: Off keeps the link", cc_set(choice("de", {"fr"}), off) == choice(off, {"fr"}));
	check("CC set: As spoken", cc_set(choice("de", {"fr"}), "") == choice("", {"fr"}));
	check("CC set: CC can't show Japanese, refused", cc_set(choice("de", {"fr"}), "ja") == choice("de", {"fr"}));
	check("CC set: Polish (some letters dropped) taken", cc_set(choice(off), "pl") == choice("pl"));

	// The link's picker: CC left as it is.
	check("link set: in the order given", link_set(choice("de"), {"ja", "fr"}) == choice("de", {"ja", "fr"}));
	check("link set: none", link_set(choice("de", {"ja"}), {}) == choice("de"));
	check("link set: CC off stays off", link_set(choice(off), {"fr"}) == choice(off, {"fr"}));
	check("link set: CC's language may be on the link too", link_set(choice("de", {"fr"}), {"de", "ja"}) == choice("de", {"de", "ja"}));
	check("link set: Off and twice left out", link_set(choice(off), {off, "fr", "fr"}) == choice(off, {"fr"}));
	check("link set: As spoken can't be added", link_set(choice("de"), {""}) == choice("de"));
	check("link set: As spoken already there stays",
	      link_set(choice("de", {"", "ja"}), {"", "ja"}) == choice("de", {"", "ja"}));

	// The address, from the share link.
	const QJsonObject link{{"code", "k3j9x2"}, {"url", "https://share.vocalstack.com/k3j9x2"}, {"label", "OBS player"}};
	check("video URL from the code", share_link_url(link, true) == "https://video.vocalstack.com/k3j9x2");
	check("video URL on another base", share_link_url(link, true, "http://localhost:3000/") == "http://localhost:3000/k3j9x2");
	check("audio only: the share link's url", share_link_url(link, false) == "https://share.vocalstack.com/k3j9x2");
	check("audio only, no url given: made from the code",
	      share_link_url(QJsonObject{{"code", "abc"}}, false) == "https://share.vocalstack.com/abc");
	check("no code: no video URL", share_link_url(QJsonObject{}, true).isEmpty());

	// The link made before is found again by its label; the newest wins.
	QJsonArray links{
		QJsonObject{{"code", "share1"}, {"label", "OBS"}, {"createdAt", "2026-12-01T10:00:00Z"}},
		QJsonObject{{"code", "old"}, {"label", "OBS player"}, {"createdAt", "2026-12-01T10:00:00Z"}},
		QJsonObject{{"code", "new"}, {"label", "OBS player"}, {"createdAt", "2026-12-02T10:00:00Z"}},
	};
	check("the newest OBS player link is reused", find_player_link(links).value("code").toString() == "new");
	check("no OBS player link: none", find_player_link(QJsonArray{links.at(0)}).isEmpty());

	// A list's answer, however it is wrapped.
	check("share links: bare array", share_links_in(QJsonDocument(links)).size() == 3);
	check("share links: under shareLinks",
	      share_links_in(QJsonDocument(QJsonObject{{"shareLinks", links}})).size() == 3);
	check("share links: under data", share_links_in(QJsonDocument(QJsonObject{{"data", links}})).size() == 3);
	check("share links: none", share_links_in(QJsonDocument(QJsonObject{{"error", "x"}})).isEmpty());

	// How viewers get the languages on a link.
	const LinkSettings none, armed{true, QString()}, bcast{false, "b1"}, both{true, "b1"};
	check("pick: nothing chosen opens on this stream's link", link_pick_from(none).kind == LinkPick::StreamLink);
	check("pick: a broadcast in the dock opens on it",
	      link_pick_from(bcast) == LinkPick{LinkPick::Broadcast, "b1"});
	check("pick: a broadcast wins over a stream link", link_pick_from(both).kind == LinkPick::Broadcast);
	check("apply: nothing on a link changes nothing",
	      apply_link_pick(bcast, false, LinkPick{}) == bcast && apply_link_pick(none, false, LinkPick{}) == none);
	check("apply: this stream's link arms it and leaves the broadcast",
	      apply_link_pick(bcast, true, LinkPick{}) == armed);
	check("apply: a broadcast chosen, no stream link",
	      apply_link_pick(armed, true, LinkPick{LinkPick::Broadcast, "b2"}) == LinkSettings{false, "b2"});
	check("apply: a broadcast with no id changes nothing",
	      apply_link_pick(armed, true, LinkPick{LinkPick::Broadcast, QString()}) == armed);
	check("state: nothing on a link", link_state(false, both) == LinkState::Nothing);
	check("state: not chosen (older settings)", link_state(true, none) == LinkState::Unchosen);
	check("state: this stream's link", link_state(true, armed) == LinkState::StreamLink);
	check("state: the broadcast", link_state(true, bcast) == LinkState::Broadcast);
	check("state: a broadcast wins", link_state(true, both) == LinkState::Broadcast);

	// The line under Closed captions.
	auto note = [&](const CcChoice &c, const QString &spoken, bool dropping, bool streaming) {
		return cc_note(c, plan_captions(c, spoken), dropping, streaming);
	};
	check("note: off says nothing", note(CcChoice(), "en", false, true) == CcNote::None);
	check("note: off with languages for the link says nothing", note(choice(off, {"fr"}), "en", false, true) == CcNote::None);
	check("note: on, OBS not streaming", note(choice("de"), "en", false, false) == CcNote::NotStreaming);
	check("note: on and streaming: how viewers turn them on", note(choice("de"), "en", false, true) == CcNote::HowViewers);
	check("note: with languages on the link too, the same", note(choice("de", {"fr"}), "en", false, true) == CcNote::HowViewers);
	check("note: As spoken in Russian can't show, streaming or not",
	      note(choice(""), "ru", false, false) == CcNote::CantShow && note(choice(""), "ru", false, true) == CcNote::CantShow);
	check("note: Polish drops letters, before streaming too",
	      note(choice("pl"), "en", false, false) == CcNote::DropsLetters && note(choice("pl"), "en", false, true) == CcNote::DropsLetters);
	check("note: dropping, measured, comes first", note(choice("pl"), "en", true, true) == CcNote::Dropping);
	check("note: dropping in a language CC shows in full", note(choice("de"), "en", true, true) == CcNote::Dropping);

	// On Auto detect with As spoken, a language heard that CC can't show: for the note alone.
	check("heard: Russian on Auto detect, As spoken, running: named", cc_heard_cant_show(choice(""), "", "ru", true) == "ru");
	check("heard: a spoken language is set: what is heard does not count", cc_heard_cant_show(choice(""), "en", "ru", true).isEmpty());
	check("heard: not running: what was heard no longer counts", cc_heard_cant_show(choice(""), "", "ru", false).isEmpty());
	check("heard: nothing yet", cc_heard_cant_show(choice(""), "", "", true).isEmpty());
	check("heard: English, Polish (some letters dropped): CC shows them",
	      cc_heard_cant_show(choice(""), "", "en", true).isEmpty() && cc_heard_cant_show(choice(""), "", "pl", true).isEmpty());
	check("heard: CC in German, Russian heard: German is still sent", cc_heard_cant_show(choice("de"), "", "ru", true).isEmpty());
	check("heard: CC off", cc_heard_cant_show(choice(off), "", "ru", true).isEmpty());
	p = plan_captions(choice(""), "");
	check("Auto detect, As spoken: the plan is CC as spoken whatever is heard (the sender stays set)",
	      p.cc && p.ccLanguage.isEmpty() && p.cantShow.isEmpty());

	// The first Start by hand of a new install puts the captions on the video: once, and only with nothing else chosen.
	{
		FirstStart first;
		check("first Start: captions that started with OBS's stream or recording: nothing is put on the video",
		      !place_captions_at_first_start(first));
		first.byHand = true;
		check("first Start: a new install, by hand, nothing chosen: captions go on the video", place_captions_at_first_start(first));
		FirstStart f = first;
		f.placed = true;
		check("first Start: done before (or an install from before the rule): not again", !place_captions_at_first_start(f));
		f = first;
		f.sourceExists = true;
		check("first Start: a Captions source in the collection already: left alone", !place_captions_at_first_start(f));
		f = first;
		f.closedCaptions = true;
		check("first Start: closed captions on: not added", !place_captions_at_first_start(f));
		f = first;
		f.viewerLink = true;
		check("first Start: a viewer link chosen: not added", !place_captions_at_first_start(f));
		f = first;
		f.broadcast = true;
		check("first Start: a broadcast chosen: not added", !place_captions_at_first_start(f));
	}

	// Where OBS streams to, from the service's name or a custom server's address.
	using S = StreamService;
	check("service: YouTube - RTMPS", stream_service("YouTube - RTMPS", "rtmps://a.rtmps.youtube.com:443/live2") == S::YouTube);
	check("service: YouTube - HLS, server auto", stream_service("YouTube - HLS", "auto") == S::YouTube);
	check("service: Twitch, server auto", stream_service("Twitch", "auto") == S::Twitch);
	check("service: another by name", stream_service("Facebook Live", "rtmps://live-api-s.facebook.com:443/rtmp/") == S::Other);
	check("service: custom server at YouTube", stream_service("", "rtmp://a.rtmp.youtube.com/live2") == S::YouTube);
	check("service: custom server at Twitch", stream_service("", "rtmp://live-fra.twitch.tv/app") == S::Twitch);
	check("service: custom server, no scheme, capitals", stream_service("", "A.RTMP.YouTube.com/live2") == S::YouTube);
	check("service: custom server elsewhere", stream_service("", "rtmp://live.example.com/app") == S::Other);
	check("service: a host that only ends alike", stream_service("", "rtmp://notyoutube.com/live") == S::Other &&
							      stream_service("", "rtmp://twitch.tv.example.com/app") == S::Other);
	check("service: the name only in the path", stream_service("", "rtmp://example.com/youtube.com") == S::Other);
	check("service: nothing set", stream_service("", "") == S::Other);

	// How viewers turn them on, by service, once OBS streams; the other notes as before.
	auto sent = [&](StreamService service) { return cc_note(choice("de"), plan_captions(choice("de"), "en"), false, true, service); };
	check("note: on YouTube, its own setting", sent(S::YouTube) == CcNote::HowYouTube);
	check("note: on Twitch, the CC button", sent(S::Twitch) == CcNote::HowTwitch);
	check("note: elsewhere or unknown, both", sent(S::Other) == CcNote::HowViewers);
	check("note: not streaming, whatever the service",
	      cc_note(choice("de"), plan_captions(choice("de"), "en"), false, false, S::YouTube) == CcNote::NotStreaming &&
		      cc_note(choice("de"), plan_captions(choice("de"), "en"), false, false, S::Twitch) == CcNote::NotStreaming);
	check("note: what is wrong comes before the service's own",
	      cc_note(choice("pl"), plan_captions(choice("pl"), "en"), false, true, S::YouTube) == CcNote::DropsLetters &&
		      cc_note(choice("de"), plan_captions(choice("de"), "en"), true, true, S::Twitch) == CcNote::Dropping &&
		      cc_note(choice(""), plan_captions(choice(""), "ru"), false, true, S::YouTube) == CcNote::CantShow);
	check("note: off says nothing, whatever the service", cc_note(CcChoice(), plan_captions(CcChoice(), "en"), false, true, S::Twitch) == CcNote::None);
	// The how-to for a service, which the dock says before OBS streams too.
	check("how: YouTube, Twitch, elsewhere",
	      cc_how(S::YouTube) == CcNote::HowYouTube && cc_how(S::Twitch) == CcNote::HowTwitch && cc_how(S::Other) == CcNote::HowViewers);
	check("how: as the note says it while OBS streams",
	      cc_how(S::YouTube) == sent(S::YouTube) && cc_how(S::Twitch) == sent(S::Twitch) && cc_how(S::Other) == sent(S::Other));

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
