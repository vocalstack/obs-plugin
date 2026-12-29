#pragma once

#include "workspace.hpp"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// A workspace this OBS has signed in to, as the iPhone app keeps them: its
// key and what the plugin keeps for it alone, so switching back to it finds
// everything as it was (saved-workspaces.hpp).
struct SavedWorkspace {
	Workspace workspace;
	QString apiKey, account;
	bool viaConnect = false;
	// Which icon its icon file holds, and its plan as last read.
	QString iconVersion, plan;
	QString streamKey, streamKeyId, serverUrl;
	QString transcriptionId, broadcastId, attachedBroadcastId;
	QString metadata;
	int maxDurationS = 0;
};

// What the plugin keeps between runs, in OBS's config folder
// (plugin_config/vocalstack-obs/settings.json). The API key and the stream
// key sit there as OBS keeps its own stream keys: readable by this user.
struct Settings {
	QString apiKey;
	QString account;
	// Signed in with VocalStack (Connect), not with a pasted key: its key is
	// revoked when it is signed out of. Settings kept from before this was
	// recorded count as Connect.
	bool viaConnect = false;
	// The workspace the key belongs to, as the API last named it, so it
	// shows at once next time; and which icon the icon file holds.
	Workspace workspace;
	QString workspaceIconVersion;
	// The workspace's plan ("Pay as you go") as /v1/billing last said;
	// empty: not known, or a pasted key.
	QString plan;
	// The app stream key this plugin made (POST /v1/rtmp/keys).
	QString streamKey, streamKeyId, serverUrl;
	// The live transcription each Start records into.
	QString transcriptionId;
	QString broadcastId;
	// The broadcast the transcription is attached to now, detached when
	// another is chosen.
	QString attachedBroadcastId;
	QString spokenLanguage;  // empty: detect
	// Auto detect was picked. Never so by default: an empty spokenLanguage
	// without it is a choice not made yet, and the dock puts a language there
	// before anything is shown or sent (Dock::settleSpoken).
	bool autoDetect = false;
	// The language last set, kept while on Auto detect: what One language
	// stands for when it is chosen again.
	QString oneLanguage;
	// A language, or Auto detect (empty) because someone picked it.
	void setSpoken(const QString &code)
	{
		spokenLanguage = code;
		autoDetect = code.isEmpty();
		if (!code.isEmpty())
			oneLanguage = code;
	}
	// The last language /v1/me said this person transcribed in from OBS and
	// the dock followed (a hand choice holds until it changes).
	QString lastLanguageSeen;
	// This OBS, for the API (a key made here names it); made once, kept.
	QString deviceId;
	QString captionLanguage; // empty: the spoken language
	// The transcription's name in VocalStack; empty: "OBS on <host>".
	QString transcriptionName;
	// VocalStack's recording settings, sent with the transcription:
	// speaker labels (auto, on, off), latency mode (auto, fast, accuracy).
	QString speakerLabels = "off"; // VocalStack's default
	QString latencyMode = "auto";
	// The transcription cannot be archived in VocalStack while locked.
	bool locked = false;
	// The longest live recording the plan allows, in seconds, as
	// VocalStack last said (GET /v1/realtime/capabilities); 0: unknown.
	int maxDurationS = 0;
	bool sendVideo = false;
	// OBS's audio track (mixer) sent to VocalStack, 1 to 6: a track with
	// only the microphone keeps game audio and music out of the transcript.
	int audioTrack = 1;
	// Closed captions in OBS's own stream (CEA-608), and their language
	// (empty: as spoken).
	bool streamCaptions = false;
	QString streamCaptionLanguage;
	// The CC languages: the Default CC, the one the CC button carries (a
	// code, "" for As spoken, "__off__" for none), and every language
	// chosen, the default first, then those for a link. Earlier versions
	// read the languages (and sent the first CC can show) or, before them,
	// streamCaptionLanguage alone; settings from them get the default
	// those sent.
	QString streamCaptionDefault = QStringLiteral("__off__");
	QStringList streamCaptionLanguages;
	// The language closed captions carried when their row was last on (""
	// for As spoken), kept while it is off: turned on again, they carry it
	// again.
	QString streamCaptionWas;
	// The languages earlier versions had chosen for the viewer link (viewers
	// choose theirs on its page), kept for them and used for nothing, apart
	// from closed captions'. A file from before they
	// were kept apart has them among streamCaptionLanguages.
	QStringList linkLanguages;
	// Make this stream's viewer link (the transcription's share link) at
	// each Start while no broadcast is chosen: the Viewer link row's switch.
	bool playerLink = false;
	// Subtitle files beside each OBS recording: "off", "srt" or "srt+vtt";
	// and a translated file too, in this language (empty: none).
	QString subtitles = "srt";
	QString subtitleLanguage;
	bool followObs = true;
	// Install a newer release when one is out and nothing is being
	// transcribed (else the dock offers it).
	bool autoUpdate = true;
	// The dock was put on screen once; after that OBS keeps where it is.
	bool dockShown = false;
	// This install has had the captions on the video (put in a scene from
	// the dock, or found in the scene collection): the first Start of one
	// that never did puts them there (src/caption-plan.hpp FirstStart).
	// False only for a new install: a settings file from before this was
	// kept reads as true, so nobody who already uses the plugin gets
	// captions put on their video.
	bool captionsPlaced = false;
	// Captions were started by hand on this install once (the button, Start
	// now or a hotkey) and ran: only from then on do they start and stop
	// with OBS's stream or recording (followObs), so a new install's first
	// captions never come unasked, on air (src/start-view.hpp follows).
	// False only for a new install: a settings file from before this was
	// kept reads as true, so nothing changes for an install already in use.
	bool startedByHand = false;
	// Why the last transcription stopped at its longest length, shown in the
	// dock until the next Start or until dismissed (empty cutLine1: none),
	// so it is there after OBS restarts too. cutButton: "upgrade",
	// "support" or empty; cutUpgradePlan: the plan Upgrade names.
	QString cutLine1, cutLine2, cutButton, cutUpgradePlan;
	// Metadata for each broadcast's streams, as JSON (metadata.hpp):
	// {"<broadcast id, or _none>": [{"key", "system", "value"}, …]}.
	QString metadata;
	// The metadata fields shown in full; folded to one line until opened.
	bool metadataOpen = false;
	// Every workspace signed in to here, the one in use among them (its
	// entry may lag behind the fields above: saved_list() has it as it is
	// now). Saved as "workspaces"; a file from before has only the fields
	// above, which load() makes the list's one entry.
	QList<SavedWorkspace> saved;

	// What signing out keeps: the person's preferences and the other saved
	// workspaces, not the account, keys, workspace, broadcast or
	// transcription.
	Settings signedOut() const;

	static Settings load();
	void save() const;

	// A workspace's icon as downloaded (workspace-icons/<id>.png beside the
	// settings); saving nothing removes it.
	static QByteArray loadWorkspaceIcon(const QString &workspaceId);
	static void saveWorkspaceIcon(const QString &workspaceId, const QByteArray &png);
};
