#include "native-auth.hpp"

#include <QJsonArray>
#include <QJsonValue>

const char *const NativeAuth::CLIENT_NAME = "VocalStack for OBS";

static QString message_of(const QJsonDocument &body)
{
	const QJsonObject o = body.object();
	const QJsonValue e = o.value("error");
	if (e.isObject() && e.toObject().value("message").isString())
		return e.toObject().value("message").toString();
	if (o.value("message").isString())
		return o.value("message").toString();
	return QString();
}

QString native_auth_error(int status, const QJsonDocument &body, const QString &error)
{
	const QString said = message_of(body);
	if (!said.isEmpty())
		return said;
	if (status == 0)
		return NativeAuth::tr("Can't reach VocalStack. Check your connection and try again.");
	if (status == 429)
		return NativeAuth::tr("Too many tries. Wait a few minutes and try again.");
	if (status == 401)
		return NativeAuth::tr("That email and password don't match.");
	if (status >= 500)
		return NativeAuth::tr("VocalStack couldn't finish that. Try again in a moment.");
	return error.isEmpty() ? NativeAuth::tr("That didn't work. Try again.") : error;
}

NativeAuth::NativeAuth(Transport t, QString device, QObject *parent)
	: QObject(parent),
	  transport(std::move(t)),
	  deviceId(std::move(device))
{
}

void NativeAuth::call(const QString &method, const QString &path, const QJsonObject &body,
		      std::function<void(const QJsonObject &)> ok)
{
	inFlight = true;
	const int gen = generation;
	const bool signedIn = !accessToken.isEmpty();
	transport(method, path, accessToken, body,
		  [this, gen, signedIn, ok = std::move(ok)](int status, const QJsonDocument &answer, const QString &error) {
			  if (gen != generation)
				  return; // cancelled meanwhile
			  inFlight = false;
			  // The access token lasts about 5 minutes: a refusal after
			  // sign-in is its end, not a wrong password.
			  if (signedIn && status == 401) {
				  cancel();
				  fail(tr("That took too long. Sign in again."));
				  return;
			  }
			  if (status < 200 || status >= 300) {
				  fail(native_auth_error(status, answer, error));
				  return;
			  }
			  // GET /app/workspaces may answer a bare array.
			  ok(answer.isArray() ? QJsonObject{{"workspaces", answer.array()}} : answer.object());
		  });
}

void NativeAuth::signIn(const QString &mail, const QString &password)
{
	cancel();
	email = mail.trimmed();
	call("POST", "/app/auth/password", {{"email", email}, {"password", password}},
	     [this](const QJsonObject &o) { step(o); });
}

void NativeAuth::signUp(const QString &name, const QString &mail, const QString &password)
{
	cancel();
	email = mail.trimmed();
	// acceptTerms: the form's own Terms box, ticked before it can be sent.
	call("POST", "/app/auth/signup",
	     {{"name", name.trimmed()}, {"email", email}, {"password", password}, {"acceptTerms", true}},
	     [this](const QJsonObject &o) { step(o); });
}

void NativeAuth::verify(const QString &code)
{
	if (pendingToken.isEmpty()) {
		fail(tr("Start again: the code has expired."));
		return;
	}
	call("POST", "/app/auth/verify-email", {{"pendingAuthenticationToken", pendingToken}, {"code", code.trimmed()}},
	     [this](const QJsonObject &o) { step(o); });
}

void NativeAuth::step(const QJsonObject &o)
{
	if (o.value("pendingVerification").toBool() && !o.value("pendingAuthenticationToken").toString().isEmpty()) {
		pendingToken = o.value("pendingAuthenticationToken").toString();
		if (o.value("email").isString())
			email = o.value("email").toString();
		emit verifyNeeded(email);
		return;
	}
	const QString token = o.value("accessToken").toString();
	if (token.isEmpty()) {
		fail(o.value("termsAcceptanceRequired").toBool() ? tr("Accept the updated Terms on vocalstack.com to continue.")
								 : tr("Sign-in didn't finish. Try again."));
		return;
	}
	pendingToken.clear();
	accessToken = token;
	if (o.value("termsAcceptanceRequired").toBool()) {
		emit termsNeeded();
		return;
	}
	loadWorkspaces();
}

void NativeAuth::acceptTerms()
{
	if (accessToken.isEmpty()) {
		fail(tr("Sign in again."));
		return;
	}
	call("POST", "/app/terms/accept", {{"accept", true}}, [this](const QJsonObject &) { loadWorkspaces(); });
}

void NativeAuth::loadWorkspaces()
{
	call("GET", "/app/workspaces", {}, [this](const QJsonObject &o) {
		QList<Workspace> list;
		for (const QJsonValue v : o.value("workspaces").toArray()) {
			const Workspace w = Workspace::fromJson(v);
			if (!w.id.isEmpty())
				list << w;
		}
		if (list.size() > 1) {
			emit workspacesNeeded(list);
			return;
		}
		// One (or none: the API makes the personal one): no question.
		finishWith(list.isEmpty() ? QString() : list.first().id, list);
	});
}

void NativeAuth::chooseWorkspace(const QString &workspaceId)
{
	finishWith(workspaceId, {});
}

void NativeAuth::finishWith(const QString &workspaceId, const QList<Workspace> &workspaces)
{
	QJsonObject body{{"clientName", QString::fromLatin1(CLIENT_NAME)}, {"deviceId", deviceId}};
	body.insert("workspaceId", workspaceId.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(workspaceId));
	call("POST", "/app/auth/app-key", body, [this, workspaces](const QJsonObject &o) {
		const QString key = o.value("key").toString();
		if (key.isEmpty()) {
			fail(tr("Sign-in didn't return a key. Try again."));
			return;
		}
		Workspace ws = Workspace::fromJson(o.value("workspace"));
		if (ws.id.isEmpty() && workspaces.size() == 1)
			ws = workspaces.first();
		const QString account = o.value("accountName").toString(ws.name);
		// The access token's work is done: only the key goes on.
		accessToken.clear();
		emit done(key, account.isEmpty() ? QStringLiteral("VocalStack") : account, ws);
	});
}

void NativeAuth::resetPassword(const QString &mail)
{
	cancel();
	const QString to = mail.trimmed();
	call("POST", "/app/auth/password-reset", {{"email", to}}, [this, to](const QJsonObject &) { emit resetSent(to); });
}

void NativeAuth::cancel()
{
	generation++;
	inFlight = false;
	pendingToken.clear();
	accessToken.clear();
}

void NativeAuth::fail(const QString &message)
{
	inFlight = false;
	emit failed(message);
}
