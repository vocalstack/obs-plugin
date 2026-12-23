#include "session.hpp"

#include "api.hpp"

#include <plugin-support.h>

#include <QDateTime>
#include <QHostInfo>
#include <QJsonArray>
#include <QUrlQuery>
#include <QUuid>

// A feed that closed is opened again after 3 s, then 6, 12… up to a
// minute while it keeps closing; at once when the server closed it to
// restart (1012: a relay draining for a deploy), where the same
// subscription goes on.
static const int RESUBSCRIBE_MS = 3000;
static const int RESUBSCRIBE_MAX_MS = 60000;
static const int CLOSE_RESTART = 1012;
// The server refused what the socket asked (a caption language past the
// transcription's limit of languages).
static const int CLOSE_POLICY = 1008;
// After the network dropped the stream, it is started again this often,
// for this long: VocalStack waits about 10 minutes for audio to come back
// before it ends the transcription.
static const int OUTPUT_RETRY_MS = 5000;
static const qint64 OUTPUT_RETRY_FOR_MS = 9 * 60 * 1000;
static const char *const LOST_TEXT = QT_TRANSLATE_NOOP("Session", "Lost the connection to VocalStack. Check this "
								   "computer's internet connection; OBS is trying again.");
// Stop answers once the capture ended, within about 20 s.
static const int STOP_TIMEOUT_MS = 45000;
// Why VocalStack ended a session is waited for this long, asked once: with
// no answer, that it ended is said without the reason.
static const int END_REASON_TIMEOUT_MS = 5000;
// The key or access the socket was opened with was revoked: not opened
// again with it (the key is checked; a refused key signs the person out).
static const int CLOSE_ACCESS = 4003;
// A socket with no key open too long, or a client that fell behind:
// opened again at once.
static const int CLOSE_TOO_LONG = 4002;
static const int CLOSE_BEHIND = 4004;
// Said when VocalStack suspended the account and gave no words of its own.
static const char *const SUSPENDED_TEXT =
	QT_TRANSLATE_NOOP("Session", "Your VocalStack account is suspended. Contact support@vocalstack.com.");

Session::Session(Api *api_, Settings *settings_, QObject *parent)
	: QObject(parent),
	  api(api_),
	  settings(settings_),
	  feeds(api_),
	  resubscribeMs(RESUBSCRIBE_MS),
	  reopenEventsMs(RESUBSCRIBE_MS)
{
	connect(api, &Api::suspended, this, &Session::onSuspended);
	connect(&output, &VocalStackOutput::started, this, [this]() {
		if (st == State::Idle || st == State::Stopping) {
			output.stop();
			return;
		}
		if (!streamReady) {
			streamReady = true;
			mark("RTMP connected");
		}
		if (st == State::Live && lostSince)
			streamBack();
	});
	connect(&output, &VocalStackOutput::reconnecting, this, [this]() {
		if (!lostSince) {
			lostSince = QDateTime::currentMSecsSinceEpoch();
			checkSuspended();
		}
		emit status(tr(LOST_TEXT), Session::Level::Warn);
	});
	connect(&output, &VocalStackOutput::reconnected, this, &Session::streamBack);
	outputRetry.setSingleShot(true);
	connect(&outputRetry, &QTimer::timeout, this, [this]() {
		if (st != State::Live || output.active() || isSuspended())
			return;
		obs_log(LOG_INFO, "starting the stream to VocalStack again");
		if (!output.start(settings->serverUrl, settings->streamKey, settings->sendVideo, settings->audioTrack))
			streamLost(QString()); // OBS would not even start it: try again shortly
	});
	connect(&output, &VocalStackOutput::stopped, this, [this](const QString &error, bool keyRefused, bool lost) {
		if (keyRefused) {
			// Removed in the dashboard, or its connection revoked: the
			// next Start makes a new one.
			settings->streamKey.clear();
			settings->streamKeyId.clear();
			settings->save();
		}
		if (error.isEmpty() || st == State::Idle || st == State::Stopping)
			return;
		// Refused or cut by VocalStack: a suspension says itself.
		checkSuspended();
		// Never connected this Start: it failed, it was not lost.
		if (st == State::Live && lost && streamReady) {
			streamLost(error);
			return;
		}
		if (st == State::Starting)
			failStart(error);
		else
			end(error); // the stream died under a live session: end the rest too
	});

	connect(&feed, &WebSocket::textMessage, this, &Session::onFrame);
	connect(&feed, &WebSocket::opened, this, [this]() { resubscribeMs = RESUBSCRIBE_MS; });
	connect(&feed, &WebSocket::closed, this, [this](const QString &reason, int code) {
		if (st != State::Live || reason.isEmpty())
			return;
		obs_log(LOG_WARNING, "caption feed closed (%d): %s", code, reason.toUtf8().constData());
		if (code == CLOSE_ACCESS) {
			accessRevoked();
			return;
		}
		if (code == CLOSE_RESTART || code == CLOSE_BEHIND || code == CLOSE_TOO_LONG) {
			resubscribe.start(0);
			return;
		}
		if (code == CLOSE_POLICY && !settings->captionLanguage.isEmpty()) {
			// The caption language was refused (the transcription has all the
			// languages it may): captions as spoken instead, at once.
			settings->captionLanguage.clear();
			settings->save();
			overlayTrack.setLanguage(QString());
			emit captionLanguageRefused(reason);
			resubscribe.start(0);
			return;
		}
		resubscribe.start(resubscribeMs);
		resubscribeMs = qMin(resubscribeMs * 2, RESUBSCRIBE_MAX_MS);
	});
	resubscribe.setSingleShot(true);
	connect(&resubscribe, &QTimer::timeout, this, [this]() {
		if (st == State::Live)
			subscribe();
	});

	connect(&events, &WebSocket::textMessage, this, &Session::onEvent);
	connect(&events, &WebSocket::opened, this, [this]() {
		reopenEventsMs = RESUBSCRIBE_MS;
		ingestPoll.stop(); // the feed says it now
		// Only transcription.started is sent again on open: an end or a
		// stream.ingest sent while the feed was closed is read instead.
		if (eventsReopened)
			readTranscription();
		eventsReopened = false;
	});
	connect(&events, &WebSocket::closed, this, [this](const QString &reason, int code) {
		if (st != State::Live || reason.isEmpty())
			return;
		obs_log(LOG_WARNING, "event feed closed (%d): %s", code, reason.toUtf8().constData());
		ingestPoll.start(); // until it is back
		if (code == CLOSE_ACCESS) {
			accessRevoked();
			return;
		}
		eventsReopened = true;
		if (code == CLOSE_RESTART || code == CLOSE_BEHIND || code == CLOSE_TOO_LONG) {
			reopenEvents.start(0);
			return;
		}
		reopenEvents.start(reopenEventsMs);
		reopenEventsMs = qMin(reopenEventsMs * 2, RESUBSCRIBE_MAX_MS);
	});
	reopenEvents.setSingleShot(true);
	connect(&reopenEvents, &QTimer::timeout, this, [this]() {
		if (st == State::Live)
			openEvents();
	});

	connect(&overlayTrack, &CaptionTrack::caption, this, &Session::caption);

	// Whether VocalStack hears the stream, while the event feed is not
	// there to say so.
	ingestPoll.setInterval(5000);
	connect(&ingestPoll, &QTimer::timeout, this, &Session::pollIngest);

	broadcastPoll.setInterval(15000);
	connect(&broadcastPoll, &QTimer::timeout, this, &Session::pollBroadcast);
}

void Session::setState(State s)
{
	st = s;
	emit stateChanged(s);
}

void Session::whenLimits(Next next)
{
	if (startup.done(Startup::Limits))
		next();
	else
		afterLimits = std::move(next);
}

void Session::start()
{
	if (st != State::Idle)
		return;
	elapsed.start();
	startup.begin();
	streamReady = false;
	afterLimits = {};
	reuse = false;
	awaitingLine = false;
	setState(State::Starting);
	startSpoken = settings->spokenLanguage;
	metadataRefused = false;
	remade = false;
	suspendedText.clear();
	cutoff.reset();
	silence.reset();
	emit cutoffChanged();
	setNotes(QString(), QString());
	emit status(tr("Connecting…"), Session::Level::Warn);
	refreshLimits([this]() { prepared(Startup::Limits); });
	checkPrevious();
	ensureStreamKey([this]() {
		mark("stream key ready");
		if (!output.start(settings->serverUrl, settings->streamKey, settings->sendVideo, settings->audioTrack))
			failStart(tr("OBS could not start the stream to VocalStack (see the OBS log)"));
		else
			prepared(Startup::Launched);
	});
}

void Session::failStart(const QString &error)
{
	afterLimits = {};
	output.stop();
	setState(State::Idle);
	emit status(error, Session::Level::Error);
}

// VocalStack refused the start for the workspace's credit or the API key's
// usage cap: back to idle, and the dock says it with what to do. True when
// so.
bool Session::refusedForCredit(const QJsonDocument &doc)
{
	const QString code = Api::errorCode(doc);
	if (code != QLatin1String("insufficient_credit") && code != QLatin1String("usage_cap_reached"))
		return false;
	afterLimits = {};
	output.stop();
	setState(State::Idle);
	emit startRefused(code);
	return true;
}

// The plugin's own stream key, made once (it is shown in full only then)
// and kept with the settings.
void Session::ensureStreamKey(Next next)
{
	if (!settings->streamKey.isEmpty() && !settings->serverUrl.isEmpty()) {
		next();
		return;
	}
	QJsonObject body{{"name", QStringLiteral("OBS on %1").arg(QHostInfo::localHostName()).left(100)}};
	api->post("/v1/rtmp/keys", body,
		  [this, next, attempt = startup.attempt](int, const QJsonDocument &doc, const QString &error) {
			  if (!starting(attempt))
				  return;
			  if (!error.isEmpty()) {
				  failStart(tr("Could not get a stream key: %1").arg(error));
				  return;
			  }
			  const QJsonObject o = doc.object();
			  settings->streamKey = o.value("streamKey").toString();
			  settings->streamKeyId = o.value("id").toString();
			  settings->serverUrl = o.value("serverUrl").toString();
			  settings->save();
			  if (settings->streamKey.isEmpty() || settings->serverUrl.isEmpty()) {
				  failStart(tr("VocalStack's answer had no stream key"));
				  return;
			  }
			  next();
		  });
}

// The plan's longest live transcription: it ends there, so the
// transcription asks for all of it (VocalStack's own default is 2 hours).
void Session::refreshLimits(std::function<void()> then)
{
	api->get("/v1/realtime/capabilities", [this, then, attempt = startup.attempt,
					       key = api->key()](int, const QJsonDocument &doc, const QString &error) {
		if (key != api->key() || attempt != startup.attempt || (then && !starting(attempt)))
			return;
		if (error.isEmpty()) {
			const QJsonValue v = doc.object().value("limits").toObject().value("recordingMaxDurationS");
			const int s = v.isDouble() ? int(v.toDouble()) : 0;
			if (s > 0 && s != settings->maxDurationS) {
				settings->maxDurationS = s;
				settings->save();
				emit limitsChanged();
			}
		}
		if (then)
			then();
	});
}

bool Session::starting(Startup::Attempt attempt) const
{
	return st == State::Starting && startup.attempt == attempt;
}

void Session::mark(const char *event) const
{
	obs_log(LOG_INFO, "startup +%lld ms: %s", static_cast<long long>(elapsed.elapsed()), event);
}

void Session::checkPrevious()
{
	if (settings->transcriptionId.isEmpty()) {
		prepared(Startup::Previous);
		return;
	}
	api->get("/v1/transcriptions/" + settings->transcriptionId,
		 [this, attempt = startup.attempt](int status, const QJsonDocument &doc, const QString &error) {
			 if (!starting(attempt))
				 return;
			 const bool blocked = status == 403 && Api::errorDetails(doc).value("blocked").toBool();
			 if (!error.isEmpty() && status != 404 && !blocked) {
				 failStart(error);
				 return;
			 }
			 reuse = error.isEmpty() && startable(doc.object().value("state").toString());
			 prepared(Startup::Previous);
		 });
}

// The transcription is made once the stream key and the previous one are
// known; the limits only hold back what follows the create.
void Session::prepared(Startup::Step step)
{
	if (!startup.finish(step))
		return;
	mark(step == Startup::Launched ? "RTMP connecting"
	     : step == Startup::Limits ? "limits checked"
				       : "previous checked");
	if (step == Startup::Limits) {
		Next next;
		next.swap(afterLimits);
		if (next)
			next();
	} else if (startup.done(Startup::Launched | Startup::Previous))
		configureTranscription(false);
}

void Session::configureTranscription(bool takeover)
{
	auto configured = [this, takeover]() {
		attachBroadcast([this, takeover]() { startTranscription(takeover); });
	};
	if (reuse)
		whenLimits([this, configured]() { applyTranscriptionSettings(configured); });
	else
		createTranscription(configured);
}

// Not stopped yet: started here (idle), or still running from before
// (pending, live, paused), which this Start takes over.
bool Session::startable(const QString &state)
{
	return state.isEmpty() || state == "idle" || state == "pending" || state == "live" || state == "paused";
}

// "OBS on Alexs-MacBook-Pro": the computer's name, without macOS's .local.
static QString default_name()
{
	QString host = QHostInfo::localHostName();
	if (host.endsWith(".local"))
		host.chop(6);
	return QStringLiteral("OBS on %1").arg(host);
}

// VocalStack's capture settings for the transcription, from the dock.
QJsonObject Session::recordingSettings() const
{
	QJsonObject s{
		{"spokenLanguage", settings->spokenLanguage.isEmpty() ? QJsonValue() : QJsonValue(settings->spokenLanguage)},
		{"speakerLabels", settings->speakerLabels.isEmpty() ? "off" : settings->speakerLabels},
		{"latencyMode", settings->latencyMode.isEmpty() ? "auto" : settings->latencyMode},
		// The language model's title and summary of the transcription: on,
		// as the dashboard has it (VocalStack's own default is off).
		{"summary", true},
		{"title", true},
		{"summaryTranslations", true},
	};
	if (settings->maxDurationS > 0)
		s.insert("maxDurationS", settings->maxDurationS);
	return s;
}

// VocalStack would not take the transcription length asked for (the plan's
// limit it gave before has changed): once more without it. True when so.
bool Session::dropLimit(const QJsonDocument &doc)
{
	if (settings->maxDurationS <= 0 || Api::errorCode(doc) != "invalid_options")
		return false;
	obs_log(LOG_WARNING, "VocalStack refused maxDurationS %d: asking without it", settings->maxDurationS);
	settings->maxDurationS = 0;
	settings->save();
	emit limitsChanged();
	return true;
}

// VocalStack turned the request down as it was (not a timeout, an outage
// or a limit): worth asking once more without the metadata.
static bool refused(int status)
{
	return status == 400 || status == 422;
}

QList<metadata::Row> Session::metadataSent() const
{
	return sentMetadataTo == settings->transcriptionId ? sentMetadata : QList<metadata::Row>();
}

void Session::noteSent(const QList<metadata::Row> &meta)
{
	sentMetadata = meta;
	sentMetadataTo = settings->transcriptionId;
}

void Session::createTranscription(Next next)
{
	QJsonObject body{
		{"name", settings->transcriptionName.isEmpty() ? default_name() : settings->transcriptionName},
		{"source", QJsonObject{{"kind", "stream"}, {"url", settings->serverUrl}}},
		{"settings", recordingSettings()},
		// The stream's video is kept with its audio.
		{"keepVideo", true},
	};
	// Linked as it is made: no PUT after.
	if (!settings->broadcastId.isEmpty())
		body.insert("broadcasts", QJsonArray{settings->broadcastId});
	const QList<metadata::Row> meta = metadataRefused ? QList<metadata::Row>() : metadataNow();
	const QJsonObject metaPatch = metadata::patchOf(meta);
	if (!metaPatch.isEmpty())
		body.insert("metadata", metaPatch);
	mark("creating transcription");
	// Sent again after a timeout, answered as the first was: not made twice.
	const QString once = QUuid::createUuid().toString(QUuid::WithoutBraces);
	api->post("/v1/transcriptions/live", body, once,
		  [this, next, body, meta, attempt = startup.attempt](int status, const QJsonDocument &doc,
								      const QString &error) {
			  if (!starting(attempt))
				  return;
			  if (!error.isEmpty()) {
				  if (refusedForCredit(doc))
					  return;
				  if (dropLimit(doc)) {
					  createTranscription(next);
					  return;
				  }
				  // Refused (not a timeout or an outage): the metadata may be why.
				  if (body.contains("metadata") && refused(status)) {
					  obs_log(LOG_WARNING, "metadata refused, starting without it: %s",
						  error.toUtf8().constData());
					  metadataRefused = true;
					  createTranscription(next);
					  return;
				  }
				  failStart(tr("Could not create the live transcription: %1").arg(error));
				  return;
			  }
			  settings->transcriptionId = doc.object().value("id").toString();
			  noteSent(meta);
			  const QJsonArray linked = body.value("broadcasts").toArray();
			  settings->attachedBroadcastId = linked.isEmpty() ? QString() : linked.at(0).toString();
			  settings->save();
			  mark("transcription created");
			  const bool locked = doc.object().value("locked").toBool();
			  whenLimits([this, locked, body, next]() {
				  const QString name = settings->transcriptionName.isEmpty()
							       ? default_name()
							       : settings->transcriptionName;
				  if (settings->locked != locked || name != body.value("name").toString() ||
				      recordingSettings() != body.value("settings").toObject() ||
				      (!metadataRefused && metadataNow() != metadataSent()))
					  applyTranscriptionSettings(next);
				  else
					  next();
			  });
		  });
}

// Reused transcriptions need the current dock settings. A new one already
// has them unless locked or edited while the create request was in flight.
void Session::applyTranscriptionSettings(Next next)
{
	QJsonObject body{
		{"name", settings->transcriptionName.isEmpty() ? default_name() : settings->transcriptionName},
		{"locked", settings->locked},
		{"settings", recordingSettings()},
	};
	const QList<metadata::Row> meta = metadataNow();
	const QJsonObject metaPatch = metadataRefused ? QJsonObject() : metadata::diff(metadataSent(), meta);
	if (!metaPatch.isEmpty())
		body.insert("metadata", metaPatch);
	mark("updating transcription");
	api->patch("/v1/transcriptions/" + settings->transcriptionId, body,
		   [this, next, meta, withMeta = !metaPatch.isEmpty(), attempt = startup.attempt](
			   int status, const QJsonDocument &doc, const QString &error) {
			   if (!starting(attempt))
				   return;
			   if (!error.isEmpty()) {
				   if (dropLimit(doc)) {
					   applyTranscriptionSettings(next);
					   return;
				   }
				   // Metadata VocalStack would not take does not stop the stream.
				   if (withMeta && refused(status)) {
					   obs_log(LOG_WARNING, "metadata refused, starting without it: %s",
						   error.toUtf8().constData());
					   metadataRefused = true;
					   applyTranscriptionSettings(next);
					   return;
				   }
				   failStart(tr("Could not set up the transcription: %1").arg(error));
				   return;
			   }
			   if (withMeta)
				   noteSent(meta);
			   next();
		   });
}

// The chosen broadcast in, the one before it out.
void Session::attachBroadcast(Next next)
{
	const QString base = "/v1/transcriptions/" + settings->transcriptionId + "/broadcasts/";
	const QString want = settings->broadcastId, had = settings->attachedBroadcastId;
	if (want == had) {
		next();
		return;
	}
	auto attach = [this, base, want, next]() {
		if (want.isEmpty()) {
			settings->attachedBroadcastId.clear();
			settings->save();
			next();
			return;
		}
		api->put(base + want, [this, want, next, attempt = startup.attempt](int, const QJsonDocument &,
										    const QString &error) {
			if (!starting(attempt))
				return;
			if (!error.isEmpty()) {
				failStart(tr("Could not link the broadcast: %1").arg(error));
				return;
			}
			settings->attachedBroadcastId = want;
			settings->save();
			next();
		});
	};
	if (had.isEmpty()) {
		attach();
		return;
	}
	// A detach that fails (the broadcast is gone) changes nothing that matters.
	api->del(base + had, [this, attach, attempt = startup.attempt](int, const QJsonDocument &, const QString &) {
		if (starting(attempt))
			attach();
	});
}

// Why a transcription could not start, for the dock: the plan's credit or
// caps link to the app's billing page.
static QString start_error(const QString &appBase, const QString &code, const QString &message)
{
	if (code == "insufficient_credit" || code == "usage_cap_reached" || code == "quota_exceeded")
		return QStringLiteral("%1 <a href=\"%2/billing\">%3</a>")
			.arg(message.toHtmlEscaped(), appBase, QObject::tr("Open billing"));
	return QObject::tr("Could not start captions: %1").arg(message);
}

void Session::startTranscription(bool takeover)
{
	QJsonObject body{{"keepVideo", true}};
	if (takeover)
		body.insert("takeover", true);
	// A script is followed only on a broadcast this transcription feeds.
	const QString script = settings->broadcastId.isEmpty() ? QString() : scriptId;
	if (!script.isEmpty())
		body.insert("scriptId", script);
	// A start sent again after a timeout is answered as the first was,
	// not started twice.
	const QString key = QUuid::createUuid().toString(QUuid::WithoutBraces);
	mark("requesting start");
	const QString id = settings->transcriptionId;
	api->post("/v1/transcriptions/" + id + "/start", body, key,
		  [this, takeover, script, id, attempt = startup.attempt](int code, const QJsonDocument &doc,
									  const QString &error) {
			  if (!starting(attempt)) {
				  if (error.isEmpty())
					  abandonStart(id);
				  return;
			  }
			  // The script is gone or was recorded since: start without it.
			  if (!script.isEmpty() && (code == 404 || (code == 409 && Api::errorCode(doc) == "invalid_state"))) {
				  obs_log(LOG_WARNING, "script %s refused: %s", script.toUtf8().constData(),
					  error.toUtf8().constData());
				  scriptId.clear();
				  scriptRefused = true;
				  startTranscription(takeover);
				  return;
			  }
			  if (code == 409 && !takeover && Api::errorCode(doc) == "conflict") {
				  // Another device holds this transcription: OBS takes it.
				  startTranscription(true);
				  return;
			  }
			  if (code == 409 && !remade && Api::errorCode(doc) == "invalid_state") {
				  // Stopped since it was looked at (in the dashboard): it
				  // runs only once, so a new one.
				  remade = true;
				  settings->transcriptionId.clear();
				  settings->attachedBroadcastId.clear();
				  settings->save();
				  reuse = false;
				  configureTranscription(takeover);
				  return;
			  }
			  if (!error.isEmpty()) {
				  if (!refusedForCredit(doc))
					  failStart(start_error(api->appBase(), Api::errorCode(doc), error));
				  return;
			  }
			  const QJsonObject t = doc.object().value("transcription").toObject();
			  liveId = t.value("id").toString(settings->transcriptionId);
			  followedScript = t.value("scriptId").toString();
			  scriptId.clear();
			  readyCursor = -1;
			  eventsReopened = revokedChecked = false;
			  resuming = false;
			  speakers.clear();
			  inSentence.clear();
			  overlayTrack.reset();
			  overlayTrack.setLanguage(settings->captionLanguage);
			  emit transcriptCleared();
			  emitSpeakers();
			  liveSinceMs = QDateTime::currentMSecsSinceEpoch();
			  resubscribeMs = reopenEventsMs = RESUBSCRIBE_MS;
			  mark("start accepted");
			  awaitingLine = true;
			  setState(State::Live);
			  if (scriptRefused)
				  emit status(tr("Captioning without the script: it was already used or deleted."),
					      Session::Level::Warn);
			  else
				  emit status(tr("Captioning"), Session::Level::Ok);
			  scriptRefused = false;
			  ingestPoll.start();
			  openEvents();
			  // Always: the transcript panel reads it too, and the preview
			  // captions can be turned on while live.
			  subscribe();
			  feeds.start(liveId);
			  // Changed in the dock while connecting: VocalStack takes it now.
			  if (settings->spokenLanguage != startSpoken)
				  setSpokenLanguage(settings->spokenLanguage, startSpoken);
			  if (settings->broadcastId != settings->attachedBroadcastId)
				  switchBroadcast(settings->attachedBroadcastId);
			  sendMetadata();
			  wentLive = liveId;
			  emit live(liveId, liveSinceMs);
			  if (!settings->broadcastId.isEmpty()) {
				  broadcastPoll.start();
				  pollBroadcast();
			  }
		  });
}

void Session::stop()
{
	end(QString());
}

// The stream failed, or Stop was pressed, while the start was on its way:
// no live transcription is left running for nobody. One another Start has
// taken up since is left to it.
void Session::abandonStart(const QString &id)
{
	if (id.isEmpty() || id == liveId || (st != State::Idle && id == settings->transcriptionId))
		return;
	obs_log(LOG_INFO, "stopping %s: its start came back after the Start was given up", id.toUtf8().constData());
	const QString base = "/v1/transcriptions/" + id;
	api->post(base + "/pause", {}, [this, base](int, const QJsonDocument &, const QString &) {
		api->postWaiting(base + "/stop", {}, STOP_TIMEOUT_MS, [](int, const QJsonDocument &, const QString &) {});
	});
}

// Stop, and say `error` once stopped when the stop was not asked for.
CutoffText Session::cutoffText() const
{
	return st == State::Live ? cutoff.live(QDateTime::currentMSecsSinceEpoch()) : CutoffText();
}

// Ended at the cut: the session stops as asked for (no error), and the
// dock is told why, with what to do (CutoffText::button).
void Session::endAtCut()
{
	if (st != State::Live)
		return;
	const CutoffText t = cutoff.ended(settings->maxDurationS);
	end(QString());
	emit cut(t);
}

int Session::cutLeftS() const
{
	return st == State::Live ? cutoff.leftS(QDateTime::currentMSecsSinceEpoch()) : -1;
}

// Why VocalStack ends a transcription over what it costs: the workspace's
// credit, or the API key's usage cap.
static bool credit_reason(const QString &reason)
{
	return reason == QLatin1String("out_of_credit") || reason == QLatin1String("usage_cap_reached");
}

// Ended for the credit or the cap: the session stops as asked for (no
// error), and the dock is told why, with what to do.
void Session::endForCredit(const QString &reason)
{
	if (st != State::Live)
		return;
	end(QString());
	emit creditStop(reason);
}

// VocalStack ended it. Without a reason here (transcription.ended has
// none, nor has a feed opened again): at the cut's time, it was the cut;
// else the transcription says why (endReason), once the session has
// stopped.
void Session::endByVocalStack(const QString &reason)
{
	checkSuspended();
	if (credit_reason(reason)) {
		endForCredit(reason);
		return;
	}
	if (cutoff.cutDue(QDateTime::currentMSecsSinceEpoch())) {
		endAtCut();
		return;
	}
	const QString id = wentLive;
	if (!reason.isEmpty() || id.isEmpty() || st != State::Live) {
		end(tr("VocalStack ended the session"));
		return;
	}
	end(QString());
	api->getWithin(
		"/v1/transcriptions/" + id, END_REASON_TIMEOUT_MS,
		[this, attempt = startup.attempt, key = api->key()](int, const QJsonDocument &doc, const QString &) {
			// Started again, signed out or suspended since: no longer said.
			if (st != State::Idle || attempt != startup.attempt || key != api->key() || isSuspended())
				return;
			const QString why = doc.object().value("endReason").toString();
			if (credit_reason(why))
				emit creditStop(why);
			else
				emit status(tr("VocalStack ended the session"), Session::Level::Error);
		});
}

void Session::end(const QString &error, Session::Level level)
{
	if (st == State::Idle || st == State::Stopping)
		return;
	afterLimits = {};
	const bool wasLive = st == State::Live;
	setState(State::Stopping);
	outputRetry.stop();
	lostSince = 0;
	ingestPoll.stop();
	broadcastPoll.stop();
	resubscribe.stop();
	reopenEvents.stop();
	feed.close();
	events.close();
	overlayTrack.clear();
	feeds.stop();
	output.stop();
	emit listeners(-1);

	auto done = [this, error, level]() {
		if (!wentLive.isEmpty())
			emit ended(wentLive);
		wentLive.clear();
		liveId.clear();
		followedScript.clear();
		setState(State::Idle);
		if (isSuspended())
			emit status(suspendedText, Session::Level::Error);
		else if (error.isEmpty())
			emit status(tr("Stopped"), Session::Level::Ok);
		else
			emit status(error, level);
		emit cutoffChanged();
	};
	// Suspended: VocalStack ended it already, and refuses a pause or stop.
	if (!wasLive || liveId.isEmpty() || isSuspended()) {
		done();
		return;
	}
	// A live transcription is paused before it can be stopped.
	const QString base = "/v1/transcriptions/" + liveId;
	api->post(base + "/pause", {}, [this, base, done](int, const QJsonDocument &, const QString &) {
		// Stop waits for the capture to end (up to about 20 s) and answers
		// the ended transcription; a timeout here would read as a failure.
		api->postWaiting(base + "/stop", {}, STOP_TIMEOUT_MS,
				 [this, done](int, const QJsonDocument &, const QString &stopError) {
					 done();
					 if (!stopError.isEmpty() && !isSuspended())
						 emit status(tr("Stopped, but VocalStack said: %1").arg(stopError),
							     Session::Level::Warn);
				 });
	});
}

void Session::subscribe()
{
	if (liveId.isEmpty())
		return;
	QUrl url(api->apiBase() + "/v1/transcriptions/" + liveId + "/subscribe");
	url.setScheme(url.scheme() == "http" ? "ws" : "wss");
	if (!settings->captionLanguage.isEmpty()) {
		QUrlQuery q;
		q.addQueryItem("lang", settings->captionLanguage);
		url.setQuery(q);
	}
	readyCursor = -1;
	feed.open(url, {{"Authorization", "Bearer " + api->key().toUtf8()},
			{"User-Agent", QByteArray("vocalstack-obs/") + PLUGIN_VERSION}});
}

// The transcription's event feed: where the stream's audio stands
// (stream.ingest), the transcription ending (transcription.ended).
void Session::openEvents()
{
	if (settings->transcriptionId.isEmpty())
		return;
	QUrl url(api->apiBase() + "/v1/transcriptions/" + settings->transcriptionId + "/events");
	url.setScheme(url.scheme() == "http" ? "ws" : "wss");
	events.open(url, {{"Authorization", "Bearer " + api->key().toUtf8()},
			  {"User-Agent", QByteArray("vocalstack-obs/") + PLUGIN_VERSION}});
}

void Session::setCaptionLanguage(const QString &lang)
{
	settings->captionLanguage = lang;
	settings->save();
	overlayTrack.setLanguage(lang);
	if (st == State::Live && !feed.isOpen())
		subscribe();
	else if (feed.isOpen())
		feed.sendText(QString::fromUtf8(
			QJsonDocument(QJsonObject{{"type", "subscribe.update"}, {"lang", lang}}).toJson(QJsonDocument::Compact)));
}

void Session::setSpokenLanguage(const QString &lang, const QString &was)
{
	if (st != State::Live || settings->transcriptionId.isEmpty())
		return;
	const int ask = ++spokenAsks;
	const QJsonObject body{{"settings", QJsonObject{{"spokenLanguage", lang.isEmpty() ? QJsonValue() : QJsonValue(lang)}}}};
	api->patch("/v1/transcriptions/" + settings->transcriptionId, body,
		   [this, ask, was](int, const QJsonDocument &, const QString &error) {
			   // Only the latest ask is answered for.
			   if (error.isEmpty() || ask != spokenAsks)
				   return;
			   obs_log(LOG_WARNING, "spoken language not changed: %s", error.toUtf8().constData());
			   settings->spokenLanguage = was;
			   settings->save();
			   emit spokenLanguageChanged(was);
			   emit status(tr("The spoken language could not be changed: %1").arg(error), Session::Level::Warn);
		   });
}

void Session::sendSpeakerLabels()
{
	if (st != State::Live || settings->transcriptionId.isEmpty())
		return;
	const QString mode = settings->speakerLabels.isEmpty() ? QStringLiteral("off") : settings->speakerLabels;
	api->patch("/v1/transcriptions/" + settings->transcriptionId,
		   QJsonObject{{"settings", QJsonObject{{"speakerLabels", mode}}}},
		   [](int, const QJsonDocument &, const QString &error) {
			   if (!error.isEmpty())
				   obs_log(LOG_WARNING, "speaker labels not sent: %s", error.toUtf8().constData());
		   });
}

QList<metadata::Row> Session::metadataNow() const
{
	return metadata::rowsFor(settings->metadata, settings->broadcastId);
}

void Session::sendMetadata()
{
	if (st != State::Live || settings->transcriptionId.isEmpty())
		return;
	const QList<metadata::Row> now = metadataNow();
	const QJsonObject patch = metadata::diff(metadataSent(), now);
	if (patch.isEmpty())
		return;
	const QString id = settings->transcriptionId;
	api->patch("/v1/transcriptions/" + id, QJsonObject{{"metadata", patch}},
		   [this, id, now](int, const QJsonDocument &, const QString &error) {
			   if (!error.isEmpty()) {
				   obs_log(LOG_WARNING, "metadata not sent: %s", error.toUtf8().constData());
				   emit metadataRefusedLive(error);
				   return;
			   }
			   if (id == settings->transcriptionId)
				   noteSent(now);
		   });
}

void Session::switchBroadcast(const QString &was)
{
	if (st != State::Live || settings->transcriptionId.isEmpty())
		return;
	const QString base = "/v1/transcriptions/" + settings->transcriptionId + "/broadcasts/";
	const QString want = settings->broadcastId, had = settings->attachedBroadcastId;
	if (want == had)
		return;
	const int ask = ++broadcastAsks;
	auto done = [this, ask, want, was](int, const QJsonDocument &, const QString &error) {
		if (ask != broadcastAsks)
			return; // a later choice answers for itself
		if (!error.isEmpty()) {
			obs_log(LOG_WARNING, "broadcast not changed: %s", error.toUtf8().constData());
			settings->broadcastId = was;
			settings->save();
			emit broadcastRefused(was, error);
			return;
		}
		settings->attachedBroadcastId = want;
		settings->save();
		if (want.isEmpty()) {
			broadcastPoll.stop();
			emit listeners(-1);
		} else {
			broadcastPoll.start();
			pollBroadcast();
		}
	};
	// Attaching moves the transcription there, off the one before.
	if (want.isEmpty())
		api->del(base + had, done);
	else
		api->put(base + want, done);
}

static QList<qint64> seqsOf(const QJsonValue &v)
{
	QList<qint64> seqs;
	for (const QJsonValue s : v.toArray())
		seqs.append(s.toInteger());
	return seqs;
}

static int speakerOf(const QJsonObject &row)
{
	return row.value("speaker").isDouble() ? row.value("speaker").toInt() : -1;
}

// "Name" or "Speaker 2", from VocalStack's numbering; empty until more
// than one speaker has been heard (one speaker needs no label).
QString Session::speakerLabel(int speaker) const
{
	// Speaker labels are the plugin's own choice: VocalStack separates
	// speakers whatever it is, so Off hides labels here too.
	const QString mode = settings->speakerLabels.isEmpty() ? QStringLiteral("off") : settings->speakerLabels;
	if (mode == QLatin1String("off"))
		return QString();
	const int needed = mode == QLatin1String("on") ? 1 : 2;
	if (speaker < 0 || speakers.size() < needed || !speakers.contains(speaker))
		return QString();
	const Speaker &s = speakers.value(speaker);
	return s.name.isEmpty() ? tr("Speaker %1").arg(s.number) : s.name;
}

// The caption over the preview is overlayTrack's; this is the rest: the
// transcript panel, speakers, notes and the transcription's state.
void Session::onFrame(const QString &text)
{
	const QJsonObject f = QJsonDocument::fromJson(text.toUtf8()).object();
	const QString type = f.value("type").toString();
	// A feed opened again replays what was sent before its cursor.
	if (f.value("cursor").isDouble() && f.value("cursor").toInteger() <= readyCursor)
		return;
	if (st == State::Live && awaitingLine && type == "transcript.committed") {
		awaitingLine = false;
		mark("first committed line received");
	}
	overlayTrack.onFrame(f);
	// Keeps the silence limit from any frame that says it.
	const QString silenceLine = silence.onFrame(f);
	if (type == "subscribe.ready") {
		readyCursor = f.value("lastSeq").toInteger(-1);
		const QString s = f.value("state").toString();
		if (st == State::Live && (s == "ended" || s == "finalized")) {
			liveId.clear();
			endByVocalStack();
		}
	} else if (type == "transcript.committed") {
		const QJsonObject seg = f.value("segment").toObject();
		const qint64 seq = seg.value("seq").toInteger(-1);
		if (!inSentence.contains(seq))
			emit transcriptLine(QStringLiteral("r:%1").arg(seq), seg.value("start").toDouble(-1), speakerOf(seg),
					    seg.value("text").toString());
		// The language it was spoken in, not a caption's translation.
		const QString heard = seg.value("language").toString();
		if (!heard.isEmpty())
			emit heardLanguage(heard);
	} else if (type == "transcript.sentence") {
		const QJsonObject sentence = f.value("sentence").toObject();
		const QString id = QStringLiteral("s:%1").arg(sentence.value("sentenceId").toInteger());
		if (sentence.value("status").toString() == "dropped") {
			emit transcriptRemoved({id});
			return;
		}
		QStringList rows;
		for (qint64 q : seqsOf(sentence.value("seqs")))
			if (!inSentence.contains(q)) {
				inSentence.insert(q);
				rows.append(QStringLiteral("r:%1").arg(q));
			}
		if (!rows.isEmpty())
			emit transcriptRemoved(rows);
		emit transcriptLine(id, sentence.value("start").toDouble(-1), speakerOf(sentence),
				    sentence.value("text").toString());
	} else if (type == "transcript.amended") {
		const qint64 seq = f.value("seq").toInteger(-1);
		if (!inSentence.contains(seq))
			emit transcriptLine(QStringLiteral("r:%1").arg(seq), -1,
					    f.value("speaker").isDouble() ? f.value("speaker").toInt() : -1,
					    f.value("text").toString());
	} else if (type == "transcript.corrected") {
		// Somebody corrected a line in the dashboard.
		const qint64 seq = f.value("seq").toInteger(-1);
		if (f.value("sentenceId").isDouble() && f.value("sentenceText").isString())
			emit transcriptLine(QStringLiteral("s:%1").arg(f.value("sentenceId").toInteger()), -1, -1,
					    f.value("sentenceText").toString());
		else if (!inSentence.contains(seq))
			emit transcriptLine(QStringLiteral("r:%1").arg(seq), -1, -1, f.value("text").toString());
	} else if (type == "transcript.retracted") {
		QStringList rows;
		for (qint64 q : seqsOf(f.value("seqs")))
			rows.append(QStringLiteral("r:%1").arg(q));
		emit transcriptRemoved(rows);
	} else if (type == "transcript.speakerNumbers") {
		// Every speaker's number and name, in full.
		speakers.clear();
		for (const QJsonValue v : f.value("speakers").toArray()) {
			const QJsonObject s = v.toObject();
			speakers.insert(s.value("speaker").toInt(),
					{s.value("number").toInt(), s.value("name").toString()});
		}
		emitSpeakers();
	} else if (type == "transcript.speakerNamed") {
		const int speaker = f.value("speaker").toInt();
		if (speakers.contains(speaker)) {
			speakers[speaker].name = f.value("name").toString();
			emitSpeakers();
		}
	} else if (type == "transcript.languageStatus") {
		const QString state = f.value("state").toString();
		if (state == "change_unsupported") {
			// It goes on in the language it had: the dock says so.
			const QString expected = f.value("expected").toString();
			if (settings->spokenLanguage != expected) {
				settings->spokenLanguage = expected;
				settings->save();
				emit spokenLanguageChanged(expected);
			}
			setNotes(f.value("message").toString(), feedNote);
		} else if (state == "mismatch")
			setNotes(f.value("message").toString() + " " + tr("You can change it under Spoken language."),
				 feedNote);
		else if (state == "matches")
			setNotes(QString(), feedNote);
	} else if (type == "error") {
		const QString code = f.value("code").toString();
		const QString message = f.value("message").toString();
		obs_log(LOG_WARNING, "caption feed error %s: %s", code.toUtf8().constData(),
			message.toUtf8().constData());
		// engine_lost ends the stream's transcription (the feed closes
		// next); another retryable error is the feed's own, and the
		// resubscribe that follows the close mends it.
		if (code == "engine_lost" || !f.value("retryable").toBool()) {
			feedError = true;
			setNotes(languageNote,
				 message.isEmpty() ? tr("VocalStack stopped the captions (%1)").arg(code) : message);
		}
	} else if (type == "recording.settings") {
		// Changed in the dashboard while live: the dock follows.
		const QJsonObject s = f.value("settings").toObject();
		if (s.contains("spokenLanguage")) {
			const QString l = s.value("spokenLanguage").toString();
			if (l != settings->spokenLanguage) {
				settings->spokenLanguage = l;
				settings->save();
				emit spokenLanguageChanged(l);
			}
		}
	} else if (type == "recording.expiring" || type == "recording.extended") {
		// The cut nears (10 min, 1 min), or an upgrade moved it: the live
		// card counts down (cutoffText()).
		cutoff.onFrame(f, QDateTime::currentMSecsSinceEpoch());
		emit cutoffChanged();
	} else if (type == "recording.silence") {
		// It will pause (pausesInS) or end (endsInS) if nobody speaks.
		emit status(silenceLine, Session::Level::Warn);
	} else if (type == "recording.state") {
		const QString s = f.value("state").toString();
		if (st != State::Live)
			return;
		if (s == "ended" || s == "finalized") {
			// Nothing more is transcribed: stop streaming to VocalStack
			// too. The transcription is over, so it is not paused and stopped.
			const QString reason = f.value("reason").toString();
			obs_log(LOG_WARNING, "VocalStack ended the transcription (%s)", reason.toUtf8().constData());
			liveId.clear();
			if (reason == "max_duration")
				endAtCut();
			else if (reason == "max_silence")
				end(silence.endedText(), Session::Level::Warn);
			else
				endByVocalStack(reason);
		} else if (s == "paused") {
			// Paused by VocalStack (silence) or in the dashboard, while OBS
			// still streams: left paused it would end, so it goes on.
			resume();
		} else if (s == "live") {
			resuming = false;
			emit status(tr("Captioning"), Session::Level::Ok);
		}
	}
}

void Session::resume()
{
	if (resuming || liveId.isEmpty())
		return;
	resuming = true;
	emit status(tr("Paused by VocalStack · resuming…"), Session::Level::Warn);
	api->post("/v1/transcriptions/" + liveId + "/resume", {},
		  [this](int, const QJsonDocument &, const QString &error) {
			  if (st != State::Live)
				  return;
			  if (!error.isEmpty()) {
				  resuming = false;
				  emit status(tr("Paused, and VocalStack would not resume: %1").arg(error),
					      Session::Level::Error);
			  }
		  });
}

void Session::onEvent(const QString &text)
{
	const QJsonObject f = QJsonDocument::fromJson(text.toUtf8()).object();
	const QString type = f.value("type").toString();
	if (st != State::Live)
		return;
	if (type == "stream.ingest") {
		if (f.value("transcriptionId").toString() == liveId)
			onIngest(f);
	} else if (type == "transcription.ended") {
		if (f.value("transcriptionId").toString() == liveId) {
			obs_log(LOG_WARNING, "VocalStack ended the transcription");
			liveId.clear();
			endByVocalStack();
		}
	}
}

// The network dropped the stream under a live session (OBS's own quick
// retries ran out): it is started again every few seconds while VocalStack
// still waits for it, then the session ends with `error`.
void Session::streamLost(const QString &error)
{
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	checkSuspended();
	if (!lostSince)
		lostSince = now;
	if (now - lostSince >= OUTPUT_RETRY_FOR_MS) {
		obs_log(LOG_WARNING, "the stream to VocalStack did not come back in %lld s",
			(long long)((now - lostSince) / 1000));
		end(error.isEmpty() ? tr("OBS could not reach VocalStack. Check this computer's internet connection, "
					 "then press Start again.")
				    : error);
		return;
	}
	emit status(tr(LOST_TEXT), Session::Level::Warn);
	outputRetry.start(OUTPUT_RETRY_MS);
}

// The stream flows again after a drop.
void Session::streamBack()
{
	if (st != State::Live || !lostSince)
		return;
	obs_log(LOG_INFO, "the stream to VocalStack is back after %lld s",
		(long long)((QDateTime::currentMSecsSinceEpoch() - lostSince) / 1000));
	lostSince = 0;
	outputRetry.stop();
	emit status(tr("Connected again · waiting for VocalStack to hear the stream…"), Session::Level::Warn);
}

// The live transcription read once, for what the event feed may have
// missed while it was closed: its end, or where its stream stands.
void Session::readTranscription()
{
	if (liveId.isEmpty())
		return;
	const QString id = liveId;
	api->get("/v1/transcriptions/" + id, [this, id](int, const QJsonDocument &doc, const QString &error) {
		if (st != State::Live || id != liveId || !error.isEmpty())
			return;
		const QJsonObject t = doc.object();
		const QString state = t.value("state").toString();
		if (state == "processing" || state == "ended" || state == "finalized") {
			obs_log(LOG_WARNING, "VocalStack ended the transcription (read after the event feed reopened)");
			liveId.clear();
			// This answer is the transcription's: it is not asked again.
			const QString why = t.value("endReason").toString();
			endByVocalStack(why.isEmpty() ? QStringLiteral("unknown") : why);
			return;
		}
		const QJsonObject ingest = t.value("ingest").toObject();
		if (!ingest.isEmpty())
			onIngest(ingest);
	});
}

// A socket closed with 4003: the key, or its access to this transcription,
// was revoked. The key is checked once: refused, it signs the person out
// (Api::unauthorized); still good, the transcription is out of its reach.
void Session::accessRevoked()
{
	if (revokedChecked)
		return;
	revokedChecked = true;
	resubscribe.stop();
	reopenEvents.stop();
	api->get("/v1/me", [this](int status, const QJsonDocument &doc, const QString &error) {
		if (st != State::Live || status == 401 || Api::isSuspended(status, doc))
			return; // signed out meanwhile, or suspended (onSuspended)
		if (!error.isEmpty() && status == 0) {
			// No answer: try the feeds again later, as after any close.
			revokedChecked = false;
			reopenEvents.start(RESUBSCRIBE_MAX_MS);
			resubscribe.start(RESUBSCRIBE_MAX_MS);
			return;
		}
		feedError = true;
		setNotes(languageNote, tr("VocalStack no longer lets this sign-in follow the transcription (its access "
					  "was changed in the dashboard). Captions stopped; stop and start again."));
	});
}

// Where VocalStack's pull of the stream stands.
void Session::onIngest(const QJsonObject &f)
{
	const QString state = f.value("state").toString();
	const QString detected = f.value("detected").toString(), error = f.value("error").toString();
	// While this computer's connection is down, what OBS says is what
	// matters: VocalStack's "reconnecting" only repeats it.
	if (lostSince && (state == "connecting" || state == "reconnecting"))
		return;
	if (state == "streaming")
		emit status(tr("Hearing %1").arg(detected.isEmpty() ? tr("the stream") : detected), Session::Level::Ok);
	else if (state == "connecting")
		emit status(error.isEmpty() ? tr("Waiting for audio…") : error, Session::Level::Warn);
	else if (state == "reconnecting")
		// OBS still thinks it streams, but no audio arrives: a connection
		// that died without closing, a sleeping computer, a stalled OBS.
		// VocalStack's own sentence about a "source" means nothing here.
		emit status(tr("VocalStack hears nothing from OBS. Check this computer's internet connection; "
			       "VocalStack keeps waiting for about 10 minutes."),
			    Session::Level::Warn);
	else if (state == "failed") {
		obs_log(LOG_WARNING, "VocalStack gave up on the stream: %s", error.toUtf8().constData());
		checkSuspended();
		end(tr("No audio from OBS reached VocalStack for about 10 minutes, so the session ended. "
		       "Check this computer's internet connection, then press Start again."));
	}
}

void Session::emitSpeakers()
{
	QHash<int, QString> labels;
	for (auto it = speakers.cbegin(); it != speakers.cend(); ++it)
		labels.insert(it.key(), speakerLabel(it.key()));
	emit speakerLabels(labels);
}

void Session::setNotes(const QString &language, const QString &feed)
{
	languageNote = language;
	feedNote = feed;
	QStringList warnings, errors;
	if (!feedNote.isEmpty())
		(feedError ? errors : warnings).append(feedNote);
	if (!languageNote.isEmpty())
		warnings.append(languageNote);
	emit notices(warnings, errors);
}

// Whether VocalStack hears the stream: the plugin's key's live state.
void Session::pollIngest()
{
	api->getAll("/v1/rtmp/keys", "keys", [this](int, const QJsonDocument &doc, const QString &error) {
		if (st != State::Live || !error.isEmpty() || events.isOpen() || lostSince)
			return;
		for (const QJsonValue v : doc.object().value("keys").toArray()) {
			const QJsonObject k = v.toObject();
			if (k.value("id").toString() != settings->streamKeyId)
				continue;
			const QString audio = k.value("audio").toString();
			if (k.value("live").toBool())
				emit status(tr("Hearing %1").arg(audio.isEmpty() ? tr("the stream") : audio), Session::Level::Ok);
			else
				emit status(audio.isEmpty() ? tr("Waiting for audio…") : audio, Session::Level::Warn);
		}
	});
}

// People on the broadcast's link.
void Session::pollBroadcast()
{
	if (settings->broadcastId.isEmpty())
		return;
	api->get("/v1/broadcasts/" + settings->broadcastId, [this](int, const QJsonDocument &doc, const QString &error) {
		if (st != State::Live || !error.isEmpty())
			return;
		const QJsonValue n = doc.object().value("listenersNow");
		emit listeners(n.isDouble() ? n.toInt() : 0);
	});
}

QString Session::apiKey() const
{
	return api->key();
}

// Any call answered 403 "suspended": the session stops at once, with
// nothing tried again (the stream, the feeds, the pause and stop), and
// says why.
void Session::onSuspended(const Suspension &why)
{
	const QString text = why.message.isEmpty() ? tr(SUSPENDED_TEXT) : why.message;
	const bool first = !isSuspended();
	suspendedText = text;
	suspendedWhy = why;
	suspendedKey = api->key();
	if (first)
		obs_log(LOG_WARNING, "VocalStack suspended this account: %s", text.toUtf8().constData());
	if (st == State::Starting || st == State::Live)
		end(text);
	else if (st == State::Idle && first)
		emit status(text, Session::Level::Error);
	if (first)
		emit suspended(suspendedWhy);
}

// The stream or the captions stopped unexpectedly: GET /v1/me says whether
// the account was suspended (Api::suspended then calls onSuspended).
void Session::checkSuspended()
{
	if (probing || isSuspended() || api->key().isEmpty())
		return;
	probing = true;
	api->get("/v1/me", [this](int, const QJsonDocument &, const QString &) { probing = false; });
}
