// The CC picker's choice (src/caption-plan.cpp): which language goes to CC,
// when a player link is offered, and the player's address. Run with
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

	// One language CC shows: CC in it, no offer.
	CaptionPlan p = plan_captions(choice("de"), "en");
	check("German alone: CC in German", p.cc && p.ccLanguage == "de");
	check("German alone: no player offered", !p.offerPlayer && !p.several && p.cantShow.isEmpty());

	// Off, nothing else: nothing sent, nothing offered.
	p = plan_captions(CcChoice(), "en");
	check("off: no CC, no offer", !p.cc && !p.offerPlayer);

	// The default is the one sent, whatever order the rest were chosen in.
	p = plan_captions(choice("fr", {"de"}), "en");
	check("French default, German too: CC in French", p.cc && p.ccLanguage == "fr");
	check("French default, German too: player offered for German",
	      p.offerPlayer && p.several && p.extras == QStringList{"de"} && p.cantShow.isEmpty());
	p = plan_captions(choice("de", {"ja", "fr"}), "en");
	check("German default, ja and fr: CC in German, Japanese can't show",
	      p.cc && p.ccLanguage == "de" && p.cantShow == QStringList{"ja"} && p.extras == (QStringList{"ja", "fr"}));

	// CC off, languages for the link only.
	p = plan_captions(choice(off, {"ja", "ko"}), "en");
	check("off, ja and ko: no CC, both listed, offered", !p.cc && p.cantShow == (QStringList{"ja", "ko"}) && p.offerPlayer);
	check("off, ja and ko: not several (CC carries none)", !p.several);
	p = plan_captions(choice(off, {"fr"}), "en");
	check("off, French for the link: no CC, offered", !p.cc && p.offerPlayer && p.extras == QStringList{"fr"});

	// Drops some letters: still CC, noted, not offered on its own; an
	// extra's dropped letters don't matter (the link shows them).
	p = plan_captions(choice("pl"), "en");
	check("Polish: CC in Polish, letters dropped noted", p.cc && p.ccLanguage == "pl" && p.dropsLetters == QStringList{"pl"});
	check("Polish alone: no offer", !p.offerPlayer);
	p = plan_captions(choice("de", {"pl"}), "en");
	check("Polish as an extra: no dropped letters noted", p.dropsLetters.isEmpty());

	// As spoken ("") follows the spoken language.
	p = plan_captions(choice(""), "en");
	check("As spoken, English: CC as spoken", p.cc && p.ccLanguage.isEmpty() && !p.offerPlayer);
	p = plan_captions(choice(""), "ru");
	check("As spoken, Russian: no CC, player offered for Russian", !p.cc && p.offerPlayer && p.cantShow == QStringList{"ru"});
	p = plan_captions(choice(""), "");
	check("As spoken, Auto detect: CC as spoken", p.cc && p.ccLanguage.isEmpty() && !p.offerPlayer);
	p = plan_captions(choice("", {"es"}), "zh");
	check("As spoken (Chinese) and Spanish: no CC (the default can't show)", !p.cc && p.cantShow == QStringList{"zh"});
	p = plan_captions(choice("de", {""}), "de");
	check("As spoken among the extras, the same as the default: no offer", p.cc && !p.offerPlayer);

	// Saved and read back: the default first, then the rest.
	check("languages: default first", cc_languages(choice("de", {"ja", "fr"})) == (QStringList{"de", "ja", "fr"}));
	check("languages: off has none of its own", cc_languages(choice(off, {"ja"})) == QStringList{"ja"});
	check("read back", cc_choice(true, "de", {"de", "ja", "fr"}) == choice("de", {"ja", "fr"}));
	check("read back: off is nothing", cc_choice(false, "de", {"de", "ja"}).none());
	check("read back: As spoken", cc_choice(true, "", {"", "ja"}) == choice("", {"ja"}));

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

	// Clicking in the grid.
	CcChoice c;
	c = cc_toggle(c, "de");
	check("first language CC shows, while off: the default", c == choice("de"));
	c = cc_toggle(c, "ja");
	c = cc_toggle(c, "fr");
	check("then others: for the link, in order", c == choice("de", {"ja", "fr"}));
	check("chosen: default and extras, not As spoken",
	      c.chosen("de") && c.chosen("ja") && !c.chosen("es") && !c.chosen("") && !c.chosen(off));
	c = cc_toggle(c, "de");
	check("default taken off: the next CC can show takes its place", c == choice("fr", {"ja"}));
	c = cc_toggle(c, "fr");
	check("none CC can show left: off, Japanese stays for the link", c == choice(off, {"ja"}));
	c = cc_toggle(c, "es");
	check("off, Spanish added: the default", c == choice("es", {"ja"}));
	c = cc_toggle(c, "ja");
	check("an extra taken off", c == choice("es"));
	check("Japanese clicked while off: for the link only", cc_toggle(CcChoice(), "ja") == choice(off, {"ja"}));
	check("As spoken default: a language added goes to the link", cc_toggle(choice(""), "de") == choice("", {"de"}));
	check("As spoken can't be toggled", cc_toggle(choice("de"), "") == choice("de"));

	// Choosing the default.
	check("an extra made default: the old default stays, first",
	      cc_set_default(choice("de", {"ja", "fr"}), "fr") == choice("fr", {"de", "ja"}));
	check("an unchosen language made default: chosen",
	      cc_set_default(choice("de", {"ja"}), "es") == choice("es", {"de", "ja"}));
	check("Japanese refused", cc_set_default(choice("de", {"ja"}), "ja") == choice("de", {"ja"}));
	check("off: the language stays for the link", cc_set_default(choice("de"), off) == choice(off, {"de"}));
	check("As spoken: the language stays for the link", cc_set_default(choice("de"), "") == choice("", {"de"}));
	check("As spoken to off: nothing left over", cc_set_default(choice(""), off) == choice(off));

	// Which link: a broadcast's whenever one is chosen; else by Send.
	check("broadcast chosen: its link, whatever Send is",
	      stream_link_kind(true, false) == StreamLink::Broadcast && stream_link_kind(true, true) == StreamLink::Broadcast);
	check("no broadcast, Audio + video: the video player", stream_link_kind(false, true) == StreamLink::Video);
	check("no broadcast, audio only: the transcript link", stream_link_kind(false, false) == StreamLink::Transcript);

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

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
