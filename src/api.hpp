#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QUrlQuery>

#include "suspension.hpp"

#include <functional>
#include <memory>

// VocalStack's public API (/v1), authenticated with an API key. Every call
// answers on the Qt main thread.
class Api : public QObject {
	Q_OBJECT

public:
	// `status` is 0 when no answer came (network); `error` is the API's
	// message for a failed call, or the network's.
	using Done = std::function<void(int status, const QJsonDocument &body, const QString &error)>;

	explicit Api(QObject *parent = nullptr);

	// https://api.vocalstack.com and https://app.vocalstack.com, or the
	// VOCALSTACK_API / VOCALSTACK_APP environment overrides (e2e, local).
	QString apiBase() const { return api; }
	QString appBase() const { return app; }

	void setKey(const QString &key) { apiKey = key; }
	QString key() const { return apiKey; }

	void get(const QString &path, Done done);
	// A GET whose answer is only worth having soon: it fails after
	// `timeoutMs`, and is never sent a second time.
	void getWithin(const QString &path, int timeoutMs, Done done);
	// A list read to its end: the pages `nextCursor` names are read too
	// and their `field` arrays joined, answered as one { field: [...] }.
	void getAll(const QString &path, const QString &field, Done done);
	void post(const QString &path, const QJsonObject &body, Done done);
	// A post that is safe to send again (a timeout, a 503): the API
	// answers a repeat with the same `idempotencyKey` and body as it did
	// the first, instead of acting twice.
	void post(const QString &path, const QJsonObject &body, const QString &idempotencyKey, Done done);
	// A post the API may take long to answer (a live transcription's
	// stop waits up to about 20 s for its capture to end).
	void postWaiting(const QString &path, const QJsonObject &body, int timeoutMs, Done done);
	// POST /v1/connect/revoke with `key` (not the one in use): the key
	// signs itself out. Never signs the person out; `done` may be empty.
	void revoke(const QString &key, Done done);
	// A post whose refusal never signs the person out (background pings).
	void postQuiet(const QString &path, const QJsonObject &body, Done done);
	void patch(const QString &path, const QJsonObject &body, Done done);
	void put(const QString &path, Done done);
	void del(const QString &path, Done done);
	// A delete whose refusal never signs the person out (tidying up after
	// a key that is being replaced), with `key` when given.
	void delQuiet(const QString &path, Done done, const QString &key = QString());
	// A GET with `key`, not the one in use, whose refusal signs nobody out
	// (a saved workspace's key, checked before switching to it).
	void getWithKey(const QString &key, const QString &path, Done done);
	// A call of the app's sign-in API (/app/auth/…, /app/workspaces):
	// with `bearer` (a sign-in's access token) instead of the key, or with
	// nothing when it is empty. Its refusal never signs the person out.
	void appCall(const QString &method, const QString &path, const QString &bearer, const QJsonObject &body,
		     Done done);
	// A form post without the key (OAuth's token endpoint).
	void postForm(const QString &path, const QUrlQuery &form, Done done);
	// A GET of another site's JSON at `url`, without the key (GitHub's
	// releases, for the update check).
	void getUrl(const QString &url, Done done);
	// A GET of `url` (redirects followed, no key) saved to `path`; `done`
	// gets the HTTP status and an error, or none.
	using Saved = std::function<void(int status, const QString &error)>;
	void download(const QString &url, const QString &path, Saved done);
	// A GET of a small file under the API's address (`link` is relative to
	// it), without the key: a workspace's icon. `body` is empty when it
	// failed.
	using Fetched = std::function<void(const QByteArray &body)>;
	void fetch(const QString &link, Fetched done);

	// The API's error code of a failed call's body (`insufficient_credit`,
	// `not_found`…), empty when the body is not the API's.
	static QString errorCode(const QJsonDocument &body);
	// `data.details` of a failed call's body ({ blocked: true, … }).
	static QJsonObject errorDetails(const QJsonDocument &body);
	// A 403 that says the account is suspended (code "suspended").
	static bool isSuspended(int status, const QJsonDocument &body)
	{
		return status == 403 && errorCode(body) == QLatin1String("suspended");
	}

signals:
	// The key was refused (revoked, deleted): the person must sign in again.
	void unauthorized();
	// VocalStack suspended the account (any call to the API answered 403
	// "suspended"): the API's message and reason, each empty when absent.
	void suspended(const Suspension &why);

private:
	struct Request {
		QString method, url;
		QByteArray body;
		bool hasBody = false;
		QByteArray contentType, idempotencyKey;
		bool withKey = true, quiet = false;
		// Sent instead of the key in use (a key being revoked).
		QString keyOverride;
		long timeoutMs = 20000;
		// Sent again once after a 429 or 503 that says when (Retry-After):
		// reads, and posts that carry an idempotency key.
		bool retried = false;
	};

	void send(Request req, Done done);

	struct Pages;
	void getPage(std::shared_ptr<Pages> pages, const QString &cursor);

	QString api, app, apiKey;
};
