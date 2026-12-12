#pragma once

#include "workspace.hpp"

#include <QByteArray>
#include <QString>
#include <QStringList>

// What the plugin keeps between runs, in OBS's config folder
// (plugin_config/vocalstack-obs/settings.json). The API key and the stream
// key sit there as OBS keeps its own stream keys: readable by this user.
struct Settings {
	QString apiKey;
	QString account;
	// Signed in with VocalStack (Connect), not with a pasted key: Settings
	// offers Change, which signs in again for another workspace. Settings
	// kept from before this was recorded count as Connect.
	bool viaConnect = false;
	// The workspace the key belongs to, as the API last named it, so it
	// shows at once next time; and which icon the icon file holds.
	Workspace workspace;
	QString workspaceIconVersion;
	// The app stream key this plugin made (POST /v1/rtmp/keys).
	QString streamKey, streamKeyId, serverUrl;
	// The live transcription each Start records into.
	QString transcriptionId;
	QString broadcastId;
	// The broadcast the transcription is attached to now, detached when
	// another is chosen.
	QString attachedBroadcastId;
	QString spokenLanguage;  // empty: detect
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
	// Make a link with every language (the transcription's share link) at
	// each Start, while the CC languages call for one and no broadcast is
	// chosen.
	bool playerLink = false;
	// Subtitle files beside each OBS recording: "off", "srt" or "srt+vtt";
	// and a translated file too, in this language (empty: none).
	QString subtitles = "srt";
	QString subtitleLanguage;
	bool followObs = true;
	// Install a newer release when one is out and nothing is being
	// transcribed (else the dock offers it).
	bool autoUpdate = true;
	bool showCaptions = true;
	// The caption box's colour over the preview, "#AARRGGBB"; empty:
	// VocalStack navy at 75 %.
	QString captionBackground;
	// The dock was put on screen once; after that OBS keeps where it is.
	bool dockShown = false;
	// Why the last transcription stopped at its longest length, shown in the
	// dock until the next Start or until dismissed (empty cutLine1: none),
	// so it is there after OBS restarts too. cutButton: "upgrade",
	// "support" or empty; cutUpgradePlan: the plan Upgrade names.
	QString cutLine1, cutLine2, cutButton, cutUpgradePlan;

	// What signing out keeps: the person's preferences, not the account,
	// keys, workspace, broadcast or transcription.
	Settings signedOut() const;

	static Settings load();
	void save() const;

	// The workspace's icon as downloaded (workspace-icon.png beside the
	// settings); saving nothing removes it.
	static QByteArray loadWorkspaceIcon();
	static void saveWorkspaceIcon(const QByteArray &png);
};
