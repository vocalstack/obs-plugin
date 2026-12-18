// Sign-in and sign-up inside the dock (src/native-auth.cpp): the app's
// sign-in API is played by the test. Run with tests/run.sh.
#include "../src/native-auth.hpp"

#include <QCoreApplication>
#include <QJsonArray>
#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

struct Call {
	QString method, path, bearer;
	QJsonObject body;
	NativeAuth::Done done;
};

struct Fake {
	QList<Call> calls;
	NativeAuth::Transport transport()
	{
		return [this](const QString &m, const QString &p, const QString &b, const QJsonObject &body,
			      NativeAuth::Done d) { calls.append({m, p, b, body, std::move(d)}); };
	}
	// Answers the oldest call.
	void answer(int status, const QJsonDocument &body)
	{
		Call c = calls.takeFirst();
		c.done(status, body, QString());
	}
	void answer(int status, const QJsonObject &body) { answer(status, QJsonDocument(body)); }
};

struct Seen {
	QStringList events;
	QString key, account, error, email;
	Workspace workspace;
	QList<Workspace> workspaces;
	void watch(NativeAuth &a)
	{
		QObject::connect(&a, &NativeAuth::verifyNeeded, [this](const QString &e) {
			events << "verify";
			email = e;
		});
		QObject::connect(&a, &NativeAuth::termsNeeded, [this]() { events << "terms"; });
		QObject::connect(&a, &NativeAuth::workspacesNeeded, [this](const QList<Workspace> &l) {
			events << "workspaces";
			workspaces = l;
		});
		QObject::connect(&a, &NativeAuth::done, [this](const QString &k, const QString &n, const Workspace &w) {
			events << "done";
			key = k;
			account = n;
			workspace = w;
		});
		QObject::connect(&a, &NativeAuth::failed, [this](const QString &m) {
			events << "failed";
			error = m;
		});
		QObject::connect(&a, &NativeAuth::resetSent, [this](const QString &e) {
			events << "reset";
			email = e;
		});
	}
};

static QJsonObject ws(const char *id, const char *name, bool personal = false)
{
	return {{"id", id}, {"name", name}, {"personal", personal}};
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);

	{
		// Sign-up: a code is emailed, then one workspace, then the key.
		Fake f;
		NativeAuth a(f.transport(), "dev-1");
		Seen s;
		s.watch(a);
		a.signUp(" Alex ", " alex@example.com ", "longenough");
		check("sign-up posts to /app/auth/signup", f.calls.size() == 1 && f.calls[0].path == "/app/auth/signup");
		check("sign-up sends acceptTerms true", f.calls[0].body.value("acceptTerms").toBool());
		check("sign-up trims name and email", f.calls[0].body.value("name").toString() == "Alex" &&
							       f.calls[0].body.value("email").toString() == "alex@example.com");
		check("sign-up sends no bearer", f.calls[0].bearer.isEmpty());
		f.answer(200, QJsonObject{{"pendingVerification", true},
					  {"email", "alex@example.com"},
					  {"pendingAuthenticationToken", "pat-1"}});
		check("a code is asked for", s.events == QStringList{"verify"} && s.email == "alex@example.com");
		a.verify(" 123456 ");
		check("verify sends the pending token and the trimmed code",
		      f.calls.size() == 1 && f.calls[0].path == "/app/auth/verify-email" &&
			      f.calls[0].body.value("pendingAuthenticationToken").toString() == "pat-1" &&
			      f.calls[0].body.value("code").toString() == "123456");
		f.answer(200, QJsonObject{{"accessToken", "at-1"}, {"user", QJsonObject{}}});
		check("then the workspaces are read with the access token",
		      f.calls.size() == 1 && f.calls[0].method == "GET" && f.calls[0].path == "/app/workspaces" &&
			      f.calls[0].bearer == "at-1");
		f.answer(200, QJsonDocument(QJsonArray{ws("w1", "Alex's workspace", true)}));
		check("one workspace: no question, the key is asked for",
		      f.calls.size() == 1 && f.calls[0].path == "/app/auth/app-key" && f.calls[0].bearer == "at-1");
		check("app-key: OBS's client name, the device, the workspace",
		      f.calls[0].body.value("clientName").toString() == "VocalStack for OBS" &&
			      f.calls[0].body.value("deviceId").toString() == "dev-1" &&
			      f.calls[0].body.value("workspaceId").toString() == "w1");
		f.answer(200, QJsonObject{{"key", "vs_key"}, {"accountName", "Alex"}, {"workspace", ws("w1", "Alex's workspace", true)}});
		check("done with the key, the account, the workspace",
		      s.events.last() == "done" && s.key == "vs_key" && s.account == "Alex" && s.workspace.id == "w1");
	}
	{
		// Sign-in straight to an access token, several workspaces: asked.
		Fake f;
		NativeAuth a(f.transport(), "dev-1");
		Seen s;
		s.watch(a);
		a.signIn("a@b.c", "pw");
		check("sign-in posts to /app/auth/password",
		      f.calls[0].path == "/app/auth/password" && f.calls[0].body.value("password").toString() == "pw");
		f.answer(200, QJsonObject{{"accessToken", "at-2"}});
		f.answer(200, QJsonObject{{"workspaces", QJsonArray{ws("w1", "Me", true), ws("w2", "Team")}}});
		check("several workspaces: the person chooses", s.events == QStringList{"workspaces"} && s.workspaces.size() == 2);
		a.chooseWorkspace("w2");
		check("the chosen workspace is the key's", f.calls[0].body.value("workspaceId").toString() == "w2");
		f.answer(200, QJsonObject{{"key", "k2"}, {"accountName", "Team"}, {"workspace", ws("w2", "Team")}});
		check("done", s.key == "k2" && s.workspace.id == "w2");
	}
	{
		// Updated Terms: asked, never accepted by itself.
		Fake f;
		NativeAuth a(f.transport(), "dev-1");
		Seen s;
		s.watch(a);
		a.signIn("a@b.c", "pw");
		f.answer(200, QJsonObject{{"accessToken", "at-3"}, {"termsAcceptanceRequired", true}});
		check("terms asked, nothing sent meanwhile", s.events == QStringList{"terms"} && f.calls.isEmpty());
		a.acceptTerms();
		check("accepting posts /app/terms/accept with the token",
		      f.calls[0].path == "/app/terms/accept" && f.calls[0].bearer == "at-3" &&
			      f.calls[0].body.value("accept").toBool());
		f.answer(200, QJsonObject{});
		check("then the workspaces", f.calls[0].path == "/app/workspaces");
		f.answer(200, QJsonObject{{"workspaces", QJsonArray{}}});
		check("no workspaces: the key for the personal one (null)",
		      f.calls[0].path == "/app/auth/app-key" && f.calls[0].body.value("workspaceId").isNull());
	}
	{
		// Failures: the API's words; a wrong code can be tried again.
		Fake f;
		NativeAuth a(f.transport(), "dev-1");
		Seen s;
		s.watch(a);
		a.signIn("a@b.c", "bad");
		f.answer(401, QJsonObject{{"code", "invalid_credentials"}, {"message", "Wrong email or password."}});
		check("a refusal says the API's message", s.events == QStringList{"failed"} && s.error == "Wrong email or password.");
		a.signUp("A", "a@b.c", "longenough");
		f.answer(200, QJsonObject{{"pendingVerification", true}, {"pendingAuthenticationToken", "pat-9"}});
		a.verify("000000");
		f.answer(400, QJsonObject{{"error", QJsonObject{{"message", "That code is wrong."}}}});
		check("a wrong code fails", s.error == "That code is wrong.");
		a.verify("111111");
		check("and can be tried again with the same pending token",
		      f.calls.size() == 1 && f.calls[0].body.value("pendingAuthenticationToken").toString() == "pat-9");
		f.answer(0, QJsonDocument());
		check("no answer: a connection message", s.error.contains("connection"));
		a.signIn("a@b.c", "pw");
		f.answer(429, QJsonDocument());
		check("rate limited: wait", s.error.contains("Wait"));
	}
	{
		// Cancel: a late answer does nothing; a key-less answer fails.
		Fake f;
		NativeAuth a(f.transport(), "dev-1");
		Seen s;
		s.watch(a);
		a.signIn("a@b.c", "pw");
		a.cancel();
		f.answer(200, QJsonObject{{"accessToken", "late"}});
		check("an answer after cancel is dropped", s.events.isEmpty() && f.calls.isEmpty());
		a.signIn("a@b.c", "pw");
		f.answer(200, QJsonObject{{"accessToken", "at"}});
		f.answer(200, QJsonObject{{"workspaces", QJsonArray{ws("w1", "Me", true)}}});
		f.answer(200, QJsonObject{{"key", ""}});
		check("an app-key answer without a key fails", s.events.last() == "failed");
		a.verify("123");
		check("verify with no pending code fails without a call", s.events.last() == "failed" && f.calls.isEmpty());
	}
	{
		Fake f;
		NativeAuth a(f.transport(), "dev-1");
		Seen s;
		s.watch(a);
		a.resetPassword(" a@b.c ");
		check("reset posts the trimmed email", f.calls[0].path == "/app/auth/password-reset" &&
							     f.calls[0].body.value("email").toString() == "a@b.c");
		f.answer(200, QJsonObject{});
		check("reset sent", s.events == QStringList{"reset"} && s.email == "a@b.c");
	}

	{
		// The access token ran out while a workspace was being chosen.
		Fake f;
		NativeAuth a(f.transport(), "dev-1");
		Seen s;
		s.watch(a);
		a.signIn("a@b.c", "pw");
		f.answer(200, QJsonObject{{"accessToken", "at"}});
		f.answer(200, QJsonObject{{"workspaces", QJsonArray{ws("w1", "Me", true), ws("w2", "Team")}}});
		a.chooseWorkspace("w2");
		f.answer(401, QJsonObject{{"code", "invalid_token"}, {"message", "Token expired."}});
		check("an expired token says sign in again, not a wrong password",
		      s.events.last() == "failed" && s.error.contains("Sign in again"));
		a.acceptTerms();
		check("and the token is gone", f.calls.isEmpty() && s.events.last() == "failed");
	}

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
