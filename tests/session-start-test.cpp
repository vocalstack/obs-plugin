#include "session.hpp"
#include "api.hpp"
#include "plugin-support.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QMap>
#include <QUrlQuery>
#include <cassert>
#include <algorithm>

const char *PLUGIN_VERSION = "test";
void obs_log(int, const char *, ...) {}
void Settings::save() const {}

static VocalStackOutput *stream;
static bool running;
VocalStackOutput::VocalStackOutput(QObject *p) : QObject(p)
{
	stream = this;
}
VocalStackOutput::~VocalStackOutput() = default;
bool VocalStackOutput::active() const
{
	return running;
}
bool VocalStackOutput::start(const QString &, const QString &, bool, int)
{
	return true;
}
void VocalStackOutput::stop()
{
	running = false;
}

WebSocket::WebSocket(QObject *p) : QObject(p) {}
WebSocket::~WebSocket() = default;
void WebSocket::open(const QUrl &, const QList<QPair<QByteArray, QByteArray>> &) {}
void WebSocket::close() {}
void WebSocket::sendText(const QString &) {}
CaptionFeeds::CaptionFeeds(Api *a, QObject *p) : QObject(p), api(a) {}
CaptionFeeds::~CaptionFeeds() = default;
void CaptionFeeds::start(const QString &) {}
void CaptionFeeds::stop() {}

static QMap<QString, Api::Done> pending;
static QJsonObject created;
Api::Api(QObject *p) : QObject(p) {}
void Api::get(const QString &path, Done done)
{
	assert(!pending.contains(path));
	pending.insert(path, done);
}
void Api::getWithin(const QString &path, int, Done done)
{
	get(path, done);
}
void Api::post(const QString &path, const QJsonObject &body, Done done)
{
	if (path.endsWith("/live"))
		created = body;
	get(path, done);
}
void Api::post(const QString &path, const QJsonObject &body, const QString &, Done done)
{
	if (path.endsWith("/live"))
		created = body;
	get(path, done);
}
void Api::postWaiting(const QString &path, const QJsonObject &, int, Done done)
{
	get(path, done);
}
void Api::patch(const QString &path, const QJsonObject &, Done done)
{
	get("PATCH " + path, done);
}
void Api::put(const QString &path, Done done)
{
	get("PUT " + path, done);
}
void Api::del(const QString &path, Done done)
{
	get("DELETE " + path, done);
}
void Api::getAll(const QString &, const QString &, Done)
{
	assert(false);
}
QString Api::errorCode(const QJsonDocument &d)
{
	return d.object()["code"].toString();
}
QJsonObject Api::errorDetails(const QJsonDocument &)
{
	return {};
}

static const QString caps = "/v1/realtime/capabilities", tx = "/v1/transcriptions/";
static void answer(const QString &path, QJsonObject body = {}, int status = 200)
{
	assert(pending.contains(path));
	pending.take(path)(status, QJsonDocument(body), status >= 400 ? "error" : "");
}

static void connected()
{
	running = true;
	stream->started();
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	Api api;
	Settings s;
	s.streamKey = "key";
	s.serverUrl = "rtmp://example.test";
	Session session(&api, &s);
	// The create waits only for the previous transcription; the start
	// waits for the limits (a changed one is PATCHed first), never for
	// the stream to connect.
	int order[] = {0, 1, 2};
	do {
		s.transcriptionId = "old";
		s.maxDurationS = 0;
		session.start();
		assert(pending.size() == 2);
		bool limitsRead = false;
		for (int step : order) {
			if (step == 0) {
				assert(!running);
				connected();
			}
			if (step == 1) {
				answer(caps, {{"limits", QJsonObject{{"recordingMaxDurationS", 1234}}}});
				limitsRead = true;
			}
			if (step == 2) {
				answer(tx + "old", {{"state", "ended"}});
				assert(pending.contains(tx + "live"));
				assert(created["settings"].toObject().contains("maxDurationS") == limitsRead);
				answer(tx + "live", {{"id", "new"}});
			}
		}
		if (pending.contains("PATCH " + tx + "new"))
			answer("PATCH " + tx + "new");
		answer(tx + "new/start");
		assert(session.state() == Session::State::Live && pending.isEmpty());
		stream->reconnecting();
		stream->reconnected();
		assert(pending.isEmpty());
		session.stop();
		answer(tx + "new/pause");
		answer(tx + "new/stop");
		assert(session.state() == Session::State::Idle);
	} while (std::next_permutation(order, order + 3));

	// Started before the stream connects: the start is not held for it.
	s.transcriptionId.clear();
	session.start();
	answer(caps);
	answer(tx + "live", {{"id", "early"}});
	answer(tx + "early/start");
	assert(session.state() == Session::State::Live && !running);
	connected();
	assert(session.state() == Session::State::Live && pending.isEmpty());
	session.stop();
	answer(tx + "early/pause");
	answer(tx + "early/stop");

	// Live before the stream ever connected, and it fails: not a drop to
	// wait out, the transcription is stopped.
	s.transcriptionId.clear();
	session.start();
	answer(caps);
	answer(tx + "live", {{"id", "unheard"}});
	answer(tx + "unheard/start");
	assert(session.state() == Session::State::Live);
	stream->stopped("failed", false, true);
	answer(tx + "unheard/pause");
	answer(tx + "unheard/stop");
	assert(session.state() == Session::State::Idle && pending.isEmpty());

	s.transcriptionId.clear();
	session.start();
	auto stale = pending.take(caps);
	session.stop();
	answer(tx + "live", {{"id", "dropped"}});
	connected();
	assert(!running && pending.isEmpty());
	s.transcriptionId.clear();
	session.start();
	connected();
	stale(200, {}, {});
	assert(pending.contains(tx + "live") && pending.contains(caps));
	answer(caps);
	s.locked = true;
	answer(tx + "live", {{"id", "locked"}});
	answer("PATCH " + tx + "locked");
	answer(tx + "locked/start", {}, 403);
	assert(!running && session.state() == Session::State::Idle);

	s.locked = false;
	s.transcriptionId.clear();
	s.streamKey.clear();
	session.start();
	answer(caps);
	assert(!pending.contains(tx + "live"));
	answer("/v1/rtmp/keys", {{"streamKey", "new-key"}, {"serverUrl", "rtmp://example.test"}});
	answer(tx + "live", {{"id", "unused"}});
	assert(pending.size() == 1 && pending.contains(tx + "unused/start"));
	// The stream fails while the start is on its way: once it is started,
	// it is stopped again.
	stream->stopped("failed", false, false);
	assert(session.state() == Session::State::Idle);
	answer(tx + "unused/start");
	answer(tx + "unused/pause");
	answer(tx + "unused/stop");
	assert(pending.isEmpty());

	session.start();
	answer(tx + "unused", {{"state", "idle"}});
	answer(caps);
	connected();
	answer("PATCH " + tx + "unused");
	answer(tx + "unused/start", {}, 403);
	s.transcriptionId.clear();
	session.start();
	connected();
	answer(caps);
	answer(tx + "live", {{"code", "invalid_options"}}, 400);
	assert(!created["settings"].toObject().contains("maxDurationS"));
	answer(tx + "live", {{"id", "retry"}});
	answer(tx + "retry/start", {}, 403);
	assert(session.state() == Session::State::Idle);

	s.transcriptionId = "locked";
	s.broadcastId = "stage";
	session.start();
	connected();
	answer(tx + "locked", {{"state", "idle"}});
	answer(caps);
	answer("PATCH " + tx + "locked");
	answer("PUT " + tx + "locked/broadcasts/stage");
	answer(tx + "locked/start", {{"code", "invalid_state"}}, 409);
	assert(created["broadcasts"].toArray() == QJsonArray{"stage"});
	answer(tx + "live", {{"id", "replacement"}});
	answer(tx + "replacement/start");
	answer("/v1/broadcasts/stage");
	assert(pending.isEmpty() && session.state() == Session::State::Live);

	// Suspended while live: the stream drops, /v1/me answers 403
	// "suspended", and the session stops with the API's words, trying
	// nothing again (no pause, no stop, no stream).
	QStringList said;
	int suspendedSignals = 0;
	QObject::connect(&session, &Session::status, [&](const QString &t, Session::Level) { said << t; });
	Suspension heard;
	QObject::connect(&session, &Session::suspended, [&](const Suspension &w) {
		suspendedSignals++;
		heard = w;
	});
	const QString why = "This account is suspended. Contact support at support@vocalstack.com.";
	const QJsonObject oldBody{{"code", "suspended"}, {"status", 403}, {"message", why}};
	api.setKey("key-a");
	stream->reconnecting();
	assert(pending.size() == 1 && pending.contains("/v1/me"));
	stream->reconnecting();
	assert(pending.size() == 1);
	emit api.suspended(Suspension::from(QJsonDocument(oldBody)));
	answer("/v1/me", oldBody, 403);
	assert(session.state() == Session::State::Idle && !running && pending.isEmpty());
	assert(session.isSuspended() && said.last() == why && suspendedSignals == 1);
	assert(heard.message == why && heard.reason.isEmpty() && heard.reasonText.isEmpty());
	assert(session.suspension().message == why);
	emit api.suspended(Suspension::from(QJsonDocument(oldBody)));
	assert(suspendedSignals == 1 && pending.isEmpty());
	stream->stopped("refused", false, false);
	assert(pending.isEmpty());
	api.setKey("key-b");
	assert(!session.isSuspended());
	api.setKey("key-a");
	assert(session.isSuspended());

	// Suspended while starting, with no words from the API: the plain
	// sentence, and a Start by hand tries again.
	session.start();
	assert(!session.isSuspended());
	emit api.suspended(Suspension());
	assert(session.state() == Session::State::Idle && suspendedSignals == 2);
	assert(said.last() == "Your VocalStack account is suspended. Contact support@vocalstack.com.");
	pending.clear();

	// The body with a reason (data.details), and the old one without.
	const QString newMessage = "This account is suspended: Payments were disputed. If you believe this is a "
				   "mistake, contact support@vocalstack.com.";
	const QJsonObject details{{"reason", "payment_dispute"},
				  {"reasonText", "Payments were disputed."},
				  {"suspendedAt", "2026-12-15T10:00:00Z"},
				  {"contact", "support@vocalstack.com"}};
	const Suspension withReason = Suspension::from(QJsonDocument(QJsonObject{
		{"code", "suspended"}, {"status", 403}, {"message", newMessage}, {"data", QJsonObject{{"details", details}}}}));
	assert(withReason.message == newMessage && withReason.reason == "payment_dispute" &&
	       withReason.reasonText == "Payments were disputed.");
	assert(withReason.subject() == "Suspended account review (payment_dispute)");
	const QString body = withReason.mailBody("ana@example.com", "Studio");
	assert(body.contains("Account: ana@example.com\n") && body.contains("Workspace: Studio\n") &&
	       body.contains("Reason code: payment_dispute\n"));
	const QUrl mail = withReason.mailto("ana@example.com", QString());
	assert(mail.isValid() && mail.scheme() == "mailto" && mail.path() == "support@vocalstack.com");
	const QUrlQuery q(mail);
	assert(q.queryItemValue("subject", QUrl::FullyDecoded) == "Suspended account review (payment_dispute)");
	assert(q.queryItemValue("body", QUrl::FullyDecoded) == withReason.mailBody("ana@example.com", QString()));
	const Suspension old = Suspension::from(QJsonDocument(oldBody));
	assert(old.message == why && old.reason.isEmpty() && old.reasonText.isEmpty());
	assert(old.subject() == "Suspended account review");
	assert(!old.mailBody(QString(), QString()).contains("Account:") &&
	       !old.mailBody(QString(), QString()).contains("Reason code:"));
	const Suspension noReason = Suspension::from(QJsonDocument(
		QJsonObject{{"code", "suspended"}, {"message", why}, {"data", QJsonObject{{"details", QJsonObject{{"suspendedAt", "x"}}}}}}));
	assert(noReason.reason.isEmpty() && noReason.reasonText.isEmpty() && noReason.message == why);
	puts("session startup passed");
}
