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
// carries: a code, "" for As spoken, or CC_OFF for none) and the other
// languages chosen, in the order chosen, for a link with every language.
// The default is never among the extras.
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

// The choice as saved: CC on or off, the default, and the languages,
// default first (as earlier versions read them: they send the first CC
// can show).
CcChoice cc_choice(bool on, const QString &ccDefault, const QStringList &languages);
QStringList cc_languages(const CcChoice &c);

// Settings from before the Default CC was kept: the first chosen language
// CC can show, as those versions sent; CC_OFF when off or none can.
QString legacy_cc_default(bool on, const QStringList &chosen, const QString &spoken);

// Whether `code` can be the Default CC: CC_OFF and As spoken always (As
// spoken in a language CC can't show sends nothing, and says so); a
// language when CC can show it, some letters dropped or not.
bool cc_can_default(const QString &code);

// The CC button's language picked: CC and the link are chosen apart, so
// the one it replaces isn't put on the link, unless the two swap (the new
// one was on the link). Refused, unchanged, when CC can't show it.
CcChoice cc_pick(const CcChoice &c, const QString &code);
// The CC button's picker: `code` (a language, As spoken or CC_OFF) for
// the CC button, the link's languages left as they are, but for the one
// now on CC (never both). Refused, unchanged, when CC can't show it.
CcChoice cc_set(const CcChoice &c, const QString &code);
// The link's picker: the link's languages are `codes`, in that order. The
// CC button is left as it is; its language, Off and a code twice are left
// out, and As spoken only stays when it was on the link already.
CcChoice link_set(const CcChoice &c, const QStringList &codes);

struct CaptionPlan {
	// Whether CC is sent, and in which language (the default).
	bool cc = false;
	QString ccLanguage;
	// The other languages, for a link; and whether CC carries a language
	// and more are chosen.
	QStringList extras;
	bool several = false;
	// The default can't go to CC, or more languages are chosen: a link
	// shows them all.
	bool offerPlayer = false;
	// The chosen languages, As spoken resolved to the spoken one where it
	// is set, that CC can't show at all; and the default's, when CC drops
	// some of its letters.
	QStringList cantShow, dropsLetters;
};

CaptionPlan plan_captions(const CcChoice &choice, const QString &spoken);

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

// Which link the offer shares. A broadcast's link stays the same from
// stream to stream, so it is offered whenever one is chosen; else the
// transcription's share link, new each stream: the video player when Send
// is Audio + video, the transcript page (captions to read) when audio only.
enum class StreamLink { Broadcast, Video, Transcript };
StreamLink stream_link_kind(bool broadcastChosen, bool sendVideo);

// How viewers get the languages on a link: this stream's own link (the
// player, or captions to read with audio only), made when transcribing
// starts and new each stream; or a broadcast's, the same every stream.
// Chosen under the Link row.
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

// What the dock says under the CC button: nothing (nothing goes on a
// link), the link not chosen yet (settings from before it was asked),
// this stream's link, or the broadcast's.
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
