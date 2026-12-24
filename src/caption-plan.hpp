#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>

// What the CC languages come to: which one goes to the stream's CC button,
// and whether a player link is worth offering. Pure: no widgets, no
// network (tests/caption-plan-test.cpp).
//
// A code is a language ("de", "pt-BR"), "" for As spoken (the spoken
// language; empty: Auto detect, taken as one CC can show), or CC_OFF.
extern const char *const CC_OFF;

// The CC button's and the link's choice: the Default CC (the one language the CC button
// carries: a code, "" for As spoken, or CC_OFF for none) and the viewer
// link's languages, in the order chosen. The two are chosen apart, each in
// its own row: a language may be closed captions' and on the link too.
struct CcChoice {
	QString ccDefault = QString::fromLatin1(CC_OFF);
	QStringList extras;

	bool off() const { return ccDefault == QLatin1String(CC_OFF); }
	// Nothing on CC and nothing for a link: CC is off altogether.
	bool none() const { return off() && extras.isEmpty(); }
	// The languages chosen in the picker's grid (As spoken is not one).
	bool chosen(const QString &code) const;
	bool operator==(const CcChoice &o) const { return ccDefault == o.ccDefault && extras == o.extras; }
	bool operator!=(const CcChoice &o) const { return !(*this == o); }
};

// The choice as earlier versions saved it, and still read it: CC on or
// off, the default, and the languages, default first, each once (they send
// the first CC can show). Read back, the link's languages are those but
// the default; a file that keeps the link's own list has them from it
// (src/settings.cpp).
CcChoice cc_choice(bool on, const QString &ccDefault, const QStringList &languages);
QStringList cc_languages(const CcChoice &c);
// The link's languages for settings from before they were kept apart:
// those of `legacy` (cc_choice); and, where this stream's link was being
// made (`playerLink`) only because closed captions As spoken could not
// show the language spoken, that language, now chosen for the link like
// any other, so the link those versions made is still made.
QStringList legacy_link_languages(const CcChoice &legacy, bool playerLink, const QString &spoken);

// Settings from before the Default CC was kept: the first chosen language
// CC can show, as those versions sent; CC_OFF when off or none can.
QString legacy_cc_default(bool on, const QStringList &chosen, const QString &spoken);

// Whether `code` can be the Default CC: CC_OFF and As spoken always (As
// spoken in a language CC can't show sends nothing, and says so); a
// language when CC can show it, some letters dropped or not.
bool cc_can_default(const QString &code);

// The CC button's picker: `code` (a language, As spoken or CC_OFF) for
// the CC button. The link's languages stay exactly as they are, that one
// among them too: one row never changes another. Refused, unchanged, when
// CC can't show it.
CcChoice cc_set(const CcChoice &c, const QString &code);
// The link's picker: the link's languages are `codes`, in that order. The
// CC button is left as it is. Off and a code twice are left out, and As
// spoken only stays when it was on the link already.
CcChoice link_set(const CcChoice &c, const QStringList &codes);

struct CaptionPlan {
	// Whether CC is sent, and in which language (the default).
	bool cc = false;
	QString ccLanguage;
	// The viewer link's languages; and whether CC carries a language and
	// the link has some too.
	QStringList extras;
	bool several = false;
	// The default's language (As spoken resolved to the spoken one where
	// it is set) when CC can't show it at all, or drops some of its
	// letters.
	QStringList cantShow, dropsLetters;
};

CaptionPlan plan_captions(const CcChoice &choice, const QString &spoken);

// On Auto detect (no spoken language `set`) with closed captions As spoken,
// the language `heard` while captions run may be one they can't show at
// all: its code then, for the note under Closed captions to name; empty
// otherwise. The note alone goes by it. What is sent stays as chosen (the
// plan goes by the language set): the sender leaves out each caption it
// can't show by itself, and the next one it can show goes out at once.
QString cc_heard_cant_show(const CcChoice &choice, const QString &set, const QString &heard, bool running);

// The first Start of a new install puts the captions on the video, as On
// video's switch does: a new install has My preview on and everything else
// off, so its first captions would show to the streamer alone, with
// nothing in the stream. Only a Start by hand (`byHand`: the button, Start
// now or a hotkey): captions that started with OBS's stream or recording
// were not asked for just then, and nothing is drawn into a picture that
// is going out because of them. Only while this install has never had them
// there (`placed`: put there by the switch or by this rule, or found in
// the scene collection; a settings file from before the rule counts as
// placed), the scene collection has no VocalStack Captions source, and
// nothing else is set to carry them: closed captions off, no viewer link,
// no broadcast.
struct FirstStart {
	bool byHand = false;
	bool placed = false;
	bool sourceExists = false;
	bool closedCaptions = false;
	bool viewerLink = false;
	bool broadcast = false;
};
bool place_captions_at_first_start(const FirstStart &first);

// Where OBS streams to, as far as closed captions care: YouTube shows them
// only once its own stream setting is changed, Twitch needs nothing.
enum class StreamService { Other, YouTube, Twitch };
// From the streaming service's settings (Settings → Stream): the name OBS
// lists it by ("YouTube - RTMPS", "Twitch"), and its server's address,
// which is all a custom server has. Other when neither says.
StreamService stream_service(const QString &name, const QString &server);

// The one line under Closed captions: what is wrong, the worst first;
// else, once they are on, how viewers get them. Nothing while they are off.
enum class CcNote {
	None,
	CantShow,     // the language chosen is one CC can't show: nothing is sent
	Dropping,     // most letters sent lately were dropped (`dropping`)
	DropsLetters, // CC drops some of the language's letters
	NotStreaming, // on, but OBS isn't streaming: CC goes into the stream only
	HowYouTube,   // on and sent to YouTube: its own setting, then the CC button
	HowTwitch,    // on and sent to Twitch: the CC button
	HowViewers,   // on and sent somewhere else, or nowhere known: both said
};
CcNote cc_note(const CcChoice &choice, const CaptionPlan &plan, bool dropping, bool streaming,
	       StreamService service = StreamService::Other);
// How viewers get them on `service`: the one of the three How notes it
// asks for. The dock says it before OBS streams too (in place of
// NotStreaming), so the line is as high then as while it streams.
CcNote cc_how(StreamService service);

// How viewers get the languages on a link: this stream's own link (the
// player, or captions to read with audio only), made when transcribing
// starts and new each stream; or a broadcast's, the same every stream.
// Which one follows the BROADCAST panel: its chosen broadcast's, or with
// none this stream's own.
struct LinkPick {
	enum Kind { StreamLink, Broadcast };
	Kind kind = StreamLink;
	// The broadcast's id, with Broadcast.
	QString broadcastId;
	bool operator==(const LinkPick &o) const { return kind == o.kind && broadcastId == o.broadcastId; }
	bool operator!=(const LinkPick &o) const { return !(*this == o); }
};

// The settings a pick lands in: playerLink (this stream's link made at
// Start) and the dock's chosen broadcast ("" for none).
struct LinkSettings {
	bool playerLink = false;
	QString broadcastId;
	bool operator==(const LinkSettings &o) const { return playerLink == o.playerLink && broadcastId == o.broadcastId; }
};

// The pick as things stand: the broadcast chosen in the dock, else this
// stream's link (what the link's languages arm when nothing was chosen
// before).
LinkPick link_pick_from(const LinkSettings &s);

// `pick` saved, when anything goes on a link (`onLink`); else the
// settings stay as they are. This stream's link: made at Start, and no
// broadcast (a broadcast's link would be the one shared). A broadcast:
// chosen, and no stream link of its own.
LinkSettings apply_link_pick(const LinkSettings &now, bool onLink, const LinkPick &pick);

// The Viewer link row as things stand: nothing (no language chosen for a
// link: `onLink` false), languages chosen and this stream's link not asked
// for (the row's switch off), this stream's link, or the broadcast's.
// `onLink` is whether languages are chosen for the link, and nothing else:
// not closed captions' language, nor the one spoken or heard. So the row's
// switch changes only when the person flicks it, picks its languages, or
// chooses a broadcast.
enum class LinkState { Nothing, Unchosen, StreamLink, Broadcast };
LinkState link_state(bool onLink, const LinkSettings &s);

// The label the plugin gives the share link it makes, so the same
// session's next check finds it again.
extern const char *const PLAYER_LINK_LABEL;

// The address to share from a transcription's share link
// ({code, url, ...}): https://video.vocalstack.com/<code> for the video
// player, else the link's own url (https://share.vocalstack.com/<code>).
QString share_link_url(const QJsonObject &shareLink, bool video,
		       const QString &videoBase = QStringLiteral("https://video.vocalstack.com"));

// The share link the plugin made before, from a transcription's share
// links (GET /v1/transcriptions/{id}/share-links): the newest one with
// PLAYER_LINK_LABEL; empty when none.
QJsonObject find_player_link(const QJsonArray &links);

// The share links in a list's answer: a bare array, or one under
// "shareLinks", "data" or "items".
QJsonArray share_links_in(const QJsonDocument &doc);
