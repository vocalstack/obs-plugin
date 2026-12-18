#pragma once

#include "workspace.hpp"

#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

#include <functional>

// Sign in and sign up inside the dock, as the iPhone app and the Chrome
// extension do: the dock's own form posts to the app's sign-in API
// (/app/auth/…), an emailed code proves the address, and the sign-in's
// access token is traded for an API key (POST /app/auth/app-key), the same
// kind VocalStack Connect gives. Only that key is kept: the password, the
// pending token and the access token live in this object until it
// finishes, and are never logged or saved. The refresh cookie the API sets
// is never read (no cookie engine).
//
// Steps, each answered by one signal:
//   signIn / signUp → verifyNeeded | termsNeeded | workspacesNeeded | done | failed
//   verify          → as above
//   acceptTerms     → workspacesNeeded | done | failed
//   chooseWorkspace → done | failed
class NativeAuth : public QObject {
	Q_OBJECT

public:
	// method, path, bearer (may be empty), body → status, body, error.
	using Done = std::function<void(int status, const QJsonDocument &body, const QString &error)>;
	using Transport = std::function<void(const QString &method, const QString &path, const QString &bearer,
					     const QJsonObject &body, Done done)>;

	static constexpr int MIN_PASSWORD = 8;
	static const char *const CLIENT_NAME;

	NativeAuth(Transport transport, QString deviceId, QObject *parent = nullptr);

	void signIn(const QString &email, const QString &password);
	void signUp(const QString &name, const QString &email, const QString &password);
	void verify(const QString &code);
	void acceptTerms();
	void chooseWorkspace(const QString &workspaceId);
	// Emails a link to set a new password; resetSent or failed.
	void resetPassword(const QString &email);
	// Forgets everything (the access token, the pending code).
	void cancel();

	bool busy() const { return inFlight; }
	QString pendingEmail() const { return email; }

signals:
	void verifyNeeded(const QString &email);
	// Signed in, but the updated Terms must be accepted first.
	void termsNeeded();
	// More than one workspace: which one the plugin works in.
	void workspacesNeeded(const QList<Workspace> &workspaces);
	void done(const QString &key, const QString &account, const Workspace &workspace);
	void failed(const QString &message);
	void resetSent(const QString &email);

private:
	void call(const QString &method, const QString &path, const QJsonObject &body,
		  std::function<void(const QJsonObject &)> ok);
	void step(const QJsonObject &answer);
	void loadWorkspaces();
	void finishWith(const QString &workspaceId, const QList<Workspace> &workspaces);
	void fail(const QString &message);

	Transport transport;
	QString deviceId;
	QString email, pendingToken, accessToken;
	bool inFlight = false;
	// Bumped by cancel(): an answer to an older call is dropped.
	int generation = 0;
};

// The message to show for a failed call: the API's, else a plain one by
// status (0: no answer).
QString native_auth_error(int status, const QJsonDocument &body, const QString &error);
