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

// The CC picker's choice: the Default CC (the one language the CC button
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

// A language clicked in the grid. Chosen: taken off (the default's place
// goes to the first other language CC can show, else CC is off). Not
// chosen: added; it becomes the default while there is none and CC can
// show it, else it goes on the link.
CcChoice cc_toggle(const CcChoice &c, const QString &code);
// `code` made the Default CC (refused, unchanged, when it can't be). The
// default it replaces stays chosen, first among the extras.
CcChoice cc_set_default(const CcChoice &c, const QString &code);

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

// Which link the offer shares. A broadcast's link stays the same from
// stream to stream, so it is offered whenever one is chosen; else the
// transcription's share link, new each stream: the video player when Send
// is Audio + video, the transcript page (captions to read) when audio only.
enum class StreamLink { Broadcast, Video, Transcript };
StreamLink stream_link_kind(bool broadcastChosen, bool sendVideo);

// How viewers get the languages on a link: this stream's own link (the
// player, or captions to read with audio only), made when transcribing
// starts and new each stream; or a broadcast's, the same every stream.
// Asked in the CC picker; Done saves it with the languages.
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

// What the picker opens with: the broadcast chosen in the dock, else this
// stream's link (what Done gives when nothing was chosen before).
LinkPick link_pick_from(const LinkSettings &s);

// Done: `pick` saved, when anything goes on a link (`onLink`); else the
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
