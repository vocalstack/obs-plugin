#pragma once

#include "cutoff.hpp"
#include "metadata.hpp"
#include "silence.hpp"
#include "caption-feeds.hpp"
#include "caption-track.hpp"
#include "settings.hpp"
#include "startup.hpp"
#include "suspension.hpp"
#include "vocalstack-output.hpp"
#include "websocket.hpp"

#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <QJsonDocument>
#include <QObject>
#include <QTimer>

#include <functional>

class Api;

// Connect RTMP, fetch limits and check the last transcription concurrently.
// A new transcription can be created during the RTMP handshake. Wait for
// the stream before changing an existing transcription or starting capture.
class Session : public QObject {
	Q_OBJECT

public:
	// Speaker labels changed: tell the transcript again.
	void refreshSpeakerLabels() { emitSpeakers(); }
	enum class State { Idle, Starting, Live, Stopping };
	// How a status reads: as it should be, a passing warning (reconnecting,
	// silence), or a failure.
	enum class Level { Ok, Warn, Error };

	Session(Api *api, Settings *settings, QObject *parent = nullptr);

	State state() const { return st; }
	void start();
	void stop();
	CutoffText cutoffText() const;
	// The seconds until the cut at the session's longest length, once
	// VocalStack has warned of it; -1 before.
	int cutLeftS() const;
	// The broadcast script the next Start follows (an id from
	// GET /v1/broadcasts/{id}/scripts); empty: none. Used once.
	void setScript(const QString &id) { scriptId = id; }
	// The script the live transcription follows, if any.
	QString followingScript() const { return followedScript; }
	// The caption language changed while live: follow it without a restart.
	void setCaptionLanguage(const QString &lang);
	// While live: the spoken language from now on (empty: Auto detect).
	// Refused, the settings go back to `was` and spokenLanguageChanged
	// says so.
	void setSpokenLanguage(const QString &lang, const QString &was);
	// While live: feed settings->broadcastId's broadcast from now on (none:
	// stop feeding one). Refused, broadcastRefused says which to go back to.
	void switchBroadcast(const QString &was);
	// While live: settings->speakerLabels from now on. The dock already
	// shows labels its way; this keeps VocalStack's transcription in step.
	void sendSpeakerLabels();
	// While live: the dock's metadata for this broadcast (settings->metadata)
	// from now on; only what changed since it was last sent.
	void sendMetadata();
	// Ask VocalStack the plan's longest live transcription (kept in the
	// settings); on sign-in, and before each Start.
	void refreshLimits(std::function<void()> then = {});
	// VocalStack suspended the account of the key in use: nothing is
	// started or tried again by itself until the next Start by hand.
	bool isSuspended() const { return !suspendedText.isEmpty() && suspendedKey == apiKey(); }
	QString suspendedMessage() const { return isSuspended() ? suspendedText : QString(); }
	Suspension suspension() const { return isSuspended() ? suspendedWhy : Suspension(); }
	// Captions in any language while live, for the stream and the scene's
	// caption sources.
	CaptionFeeds *captionFeeds() { return &feeds; }

signals:
	void stateChanged(Session::State state);
	// What the dock shows about the session. The text may carry a link
	// (HTML).
	void status(const QString &text, Session::Level level);
	// The words to caption, and who said them ("Speaker 2", a name) once
	// more than one speaker has been heard; empty words clear it.
	void caption(const QString &speaker, const QString &text);
	// Notes that stay until the next Start, one per item: warnings (the
	// speech is not the spoken language set, the plan's cutoff is near)
	// and errors (VocalStack stopped transcribing). Empty hides them.
	void notices(const QStringList &warnings, const QStringList &errors);
	// The running transcript, for the transcript panel: a line added or
	// rewritten (`id` "r:<seq>" for a row, "s:<id>" for a sentence that
	// takes its rows' place; `start` in media seconds, -1 to keep its
	// place), lines taken back, and a new transcription starting afresh.
	void transcriptLine(const QString &id, double start, int speaker, const QString &text);
	void transcriptRemoved(const QStringList &ids);
	void transcriptCleared();
	// What each speaker is called ("Speaker 2", a name), once more than one
	// has been heard; empty otherwise.
	void speakerLabels(const QHash<int, QString> &labels);
	// VocalStack refused the caption language (its limit of languages a
	// transcription, say): captions went back to the spoken language.
	void captionLanguageRefused(const QString &message);
	// The spoken language was changed in VocalStack's dashboard while
	// recording; the settings follow it.
	void spokenLanguageChanged(const QString &lang);
	// switchBroadcast failed: settings->broadcastId is back to `was`.
	void broadcastRefused(const QString &was, const QString &error);
	// VocalStack would not take a metadata change while live.
	void metadataRefusedLive(const QString &error);
	// The language a committed line was spoken in (detected on Auto, or
	// the one set), as a code; each line says it again.
	void heardLanguage(const QString &lang);
	// People on the chosen broadcast's link while live; -1 when not live
	// or no broadcast is chosen.
	void listeners(int count);
	// settings->maxDurationS was read from VocalStack.
	void limitsChanged();
	// A transcription went live (`sinceMs`: this computer's clock then, its
	// wall time 0), and the one that went live ended (stopped here or by
	// VocalStack).
	void live(const QString &transcriptionId, qint64 sinceMs);
	void ended(const QString &transcriptionId);
	// The cut nears, or an upgrade moved it (cutoffText()).
	void cutoffChanged();
	// The transcription stopped at its longest length: what the dock says
	// about it until the next Start.
	void cut(const CutoffText &text);
	// VocalStack suspended the account: the session stopped (or never
	// started), with the API's message (or a plain one) as its status.
	void suspended(const Suspension &why);
	// VocalStack stopped the captions for the workspace's credit
	// ("out_of_credit") or the API key's usage cap ("usage_cap_reached"):
	// the session stopped without an error, and the dock says why.
	void creditStop(const QString &reason);
	// VocalStack refused the start for the same ("insufficient_credit",
	// "usage_cap_reached"): back to idle, and the dock says why.
	void startRefused(const QString &code);

private:
	using Next = std::function<void()>;

	void setState(State s);
	void end(const QString &error, Session::Level level = Session::Level::Error);
	// What the live card says about the cut at the plan's longest session
	// (empty line1: nothing).
	Cutoff cutoff;
	// Silence: the warning's words, and why it ended.
	Silence silence;
	// Ended at the cut: stopped, and cut() says why.
	void endAtCut();
	// `reason`: why, when the frame that told of the end said (empty: the
	// transcription is asked).
	void endByVocalStack(const QString &reason = QString());
	void endForCredit(const QString &reason);
	void failStart(const QString &error);
	bool refusedForCredit(const QJsonDocument &doc);
	void ensureStreamKey(Next next);
	Startup startup;
	QElapsedTimer elapsed;
	bool reuse = false;
	// The stream to VocalStack connected once this Start.
	bool streamReady = false;
	// Run once the plan's limits are read (they may change the settings).
	Next afterLimits;
	void whenLimits(Next next);
	// A start sent for an attempt given up since: stopped if VocalStack
	// started it.
	void abandonStart(const QString &id);
	bool awaitingLine = false;
	bool starting(Startup::Attempt attempt) const;
	void mark(const char *event) const;
	void checkPrevious();
	void prepared(Startup::Step step);
	void configureTranscription(bool takeover);
	void createTranscription(Next next);
	void applyTranscriptionSettings(Next next);
	bool dropLimit(const QJsonDocument &doc);
	void attachBroadcast(Next next);
	void startTranscription(bool takeover);
	void readTranscription();
	void accessRevoked();
	static bool startable(const QString &state);
	QJsonObject recordingSettings() const;
	void subscribe();
	void openEvents();
	void onFrame(const QString &text);
	void onEvent(const QString &text);
	void onIngest(const QJsonObject &f);
	void setNotes(const QString &language, const QString &feed);
	void pollIngest();
	void pollBroadcast();
	void resume();
	QString speakerLabel(int speaker) const;

	Api *api;
	Settings *settings;
	VocalStackOutput output;
	// The caption feed (the transcription's subscribe socket) and its
	// event feed (where the stream's audio stands, the transcription
	// starting and ending).
	WebSocket feed, events;
	QTimer ingestPoll, resubscribe, reopenEvents, broadcastPoll;
	// The caption over the preview, in the caption language.
	CaptionTrack overlayTrack;
	CaptionFeeds feeds;
	// The transcription that went live this Start, and when (ms since the
	// epoch, this computer's clock).
	QString wentLive;
	qint64 liveSinceMs = 0;
	// The stream to VocalStack started again after the network dropped it.
	QTimer outputRetry;
	// When the network dropped the stream (ms since the epoch), 0 while
	// it flows.
	qint64 lostSince = 0;
	void streamLost(const QString &error);
	void streamBack();
	State st = State::Idle;
	// The transcription running now, empty while none is.
	QString liveId;
	// A new transcription was made this Start, the old one stopped.
	bool remade = false;
	QString scriptId, followedScript;
	bool scriptRefused = false;
	// The feed's cursor when it was (re)opened: frames at or below it
	// were seen before, and are not captions again.
	qint64 readyCursor = -1;
	// Each speaker's display number and name (transcript.speakerNumbers).
	struct Speaker {
		int number = 0;
		QString name;
	};
	QHash<int, Speaker> speakers;
	// Rows a sentence has taken in: the panel shows the sentence, not them.
	QSet<qint64> inSentence;
	void emitSpeakers();
	// The wait before a feed is opened again; it doubles while the feed
	// keeps closing.
	int resubscribeMs, reopenEventsMs;
	// A resume is on its way for a transcription VocalStack paused.
	bool resuming = false;
	QString languageNote, feedNote;
	int spokenAsks = 0; // spoken language changes asked while live
	int broadcastAsks = 0; // broadcast changes asked while live
	// The spoken language at Start: one changed while connecting is sent
	// once live.
	QString startSpoken;
	// The metadata the transcription has from this plugin, as last sent.
	QList<metadata::Row> sentMetadata;
	QString sentMetadataTo; // the transcription it went to
	// What the transcription in use has had: nothing, if the metadata went
	// to another.
	QList<metadata::Row> metadataSent() const;
	void noteSent(const QList<metadata::Row> &meta);
	QList<metadata::Row> metadataNow() const;
	// VocalStack refused this Start's metadata: the stream goes on without.
	bool metadataRefused = false;
	// The feed note is an error (VocalStack stopped), not a warning.
	bool feedError = false;
	// The event feed closed since it last opened.
	bool eventsReopened = false;
	// A 4003 close was looked into for this transcription.
	bool revokedChecked = false;
	// Why the account is suspended (empty: it is not), and the key that
	// was told so.
	QString suspendedText, suspendedKey;
	Suspension suspendedWhy;
	// GET /v1/me is on its way to learn whether a drop was a suspension.
	bool probing = false;
	QString apiKey() const;
	void onSuspended(const Suspension &why);
	void checkSuspended();
};
