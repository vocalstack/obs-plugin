// The Connect link ConnectLogin opens (src/connect-url.cpp), with and
// without a provider to sign in with. Run with tests/run.sh.
#include "../src/connect-url.hpp"

#include <QUrlQuery>
#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

static ConnectLink base_link()
{
	ConnectLink l;
	l.clientName = "OBS on studio";
	l.redirectUri = "http://127.0.0.1:54321/callback";
	l.state = "st-1";
	l.codeChallenge = "ch-1";
	return l;
}

static std::optional<QStringList> offered(const char *json, int status = 200, const QString &error = QString())
{
	return social_providers_offered(status, QJsonDocument::fromJson(json), error);
}

static bool shows(const std::optional<QStringList> &got, const QStringList &want)
{
	return got.has_value() && *got == want;
}

int main()
{
	const QString app = "https://app.vocalstack.com";
	{
		const QUrl url = connect_url(app, base_link());
		const QUrlQuery q(url);
		check("no provider: none in the link", !q.hasQueryItem("provider"));
		check("the Connect page of the app", url.scheme() == "https" && url.host() == "app.vocalstack.com" &&
							     url.path() == "/connect");
		check("the link is as before",
		      url.toString() ==
			      "https://app.vocalstack.com/connect?response_type=code&client_name=OBS on studio"
			      "&redirect_uri=http://127.0.0.1:54321/callback&state=st-1&code_challenge=ch-1"
			      "&code_challenge_method=S256&scope=read write recordings:publish&reach=account");
		check("no workspace: none in the link", !q.hasQueryItem("workspace"));
	}
	{
		ConnectLink l = base_link();
		l.provider = "google";
		const QUrlQuery q(connect_url(app, l));
		check("google: provider=google", q.queryItemValue("provider") == "google");
		check("google: one provider", q.allQueryItemValues("provider").size() == 1);
		check("google: the rest unchanged", q.queryItemValue("response_type") == "code" &&
							   q.queryItemValue("redirect_uri") == l.redirectUri &&
							   q.queryItemValue("state") == "st-1" &&
							   q.queryItemValue("code_challenge") == "ch-1" &&
							   q.queryItemValue("code_challenge_method") == "S256" &&
							   q.queryItemValue("scope") == "read write recordings:publish" &&
							   q.queryItemValue("reach") == "account");
		check("google: last in the link", q.queryItems().last().first == "provider");
		check("google: as the browser gets it",
		      connect_url(app, l).toEncoded().endsWith("&reach=account&provider=google"));
	}
	for (const SocialProvider &p : SOCIAL_PROVIDERS) {
		ConnectLink l = base_link();
		l.provider = QString::fromLatin1(p.id);
		const QString got = QUrlQuery(connect_url(app, l)).queryItemValue("provider");
		std::printf("%s provider=%s\n", got == l.provider ? "ok  " : "FAIL", p.id);
		if (got != l.provider)
			failures++;
	}
	{
		ConnectLink l = base_link();
		l.provider = "facebook";
		check("an unknown provider is left out", !QUrlQuery(connect_url(app, l)).hasQueryItem("provider"));
		l.provider = "Google";
		check("ids are lower case only", !QUrlQuery(connect_url(app, l)).hasQueryItem("provider"));
	}
	{
		ConnectLink l = base_link();
		l.workspaceId = "ws_1";
		l.provider = "github";
		const QUrlQuery q(connect_url(app, l));
		check("workspace and provider together",
		      q.queryItemValue("workspace") == "ws_1" && q.queryItemValue("provider") == "github");
	}
	check("the four providers, in order",
	      sizeof(SOCIAL_PROVIDERS) / sizeof(SOCIAL_PROVIDERS[0]) == 4 &&
		      QLatin1String(SOCIAL_PROVIDERS[0].id) == QLatin1String("google") &&
		      QLatin1String(SOCIAL_PROVIDERS[1].id) == QLatin1String("apple") &&
		      QLatin1String(SOCIAL_PROVIDERS[2].id) == QLatin1String("microsoft") &&
		      QLatin1String(SOCIAL_PROVIDERS[3].id) == QLatin1String("github"));

	check("names: Google, Apple, Microsoft, GitHub",
	      social_provider_name("google") == "Google" && social_provider_name("apple") == "Apple" &&
		      social_provider_name("microsoft") == "Microsoft" && social_provider_name("github") == "GitHub");
	check("no name for an unknown id", social_provider_name("facebook").isEmpty() && social_provider_name("").isEmpty());

	check("offered: all four, in their order whatever the list's",
	      shows(offered(R"({"socialSignIn":["github","microsoft","apple","google"]})"),
		    {"google", "apple", "microsoft", "github"}));
	check("offered: two, in their order",
	      shows(offered(R"({"socialSignIn":["github","google"]})"), {"google", "github"}));
	check("offered: one", shows(offered(R"({"socialSignIn":["apple"]})"), {"apple"}));
	check("offered: unknown names left out",
	      shows(offered(R"({"socialSignIn":["facebook","microsoft","twitter"]})"), {"microsoft"}));
	check("offered: names compared exactly",
	      shows(offered(R"({"socialSignIn":["Google","GITHUB"," apple","microsoft "]})"), {}));
	check("offered: each once",
	      shows(offered(R"({"socialSignIn":["google","google","apple"]})"), {"google", "apple"}));
	check("offered: entries that are not names left out",
	      shows(offered(R"({"socialSignIn":[1,null,true,{"id":"google"},["apple"],"github"]})"), {"github"}));
	check("offered: other fields ignored",
	      shows(offered(R"({"humanCheck":{"provider":"turnstile"},"off":["google"],"socialSignIn":["apple"]})"),
		    {"apple"}));
	check("offered: field missing (an API before it), none",
	      shows(offered(R"({"humanCheck":{"provider":"turnstile","siteKey":"k"},"off":[]})"), {}));
	check("offered: empty, none", shows(offered(R"({"socialSignIn":[]})"), {}));
	check("offered: not an array, none", shows(offered(R"({"socialSignIn":"google"})"), {}) &&
						     shows(offered(R"({"socialSignIn":{"google":true}})"), {}) &&
						     shows(offered(R"({"socialSignIn":null})"), {}));
	check("failed: no answer (network), asked again", !offered("", 0, "Couldn't connect to server").has_value());
	check("failed: an error status, asked again even with the field",
	      !offered(R"({"socialSignIn":["google"]})", 500, "VocalStack answered 500").has_value() &&
		      !offered(R"({"code":"not_found"})", 404, "Not found").has_value());
	check("failed: an answer that is not a JSON object, asked again",
	      !offered("<html>sign in to the wifi</html>").has_value() && !offered(R"(["google"])").has_value() &&
		      !offered("").has_value());
	check("failed: an error with no status, asked again",
	      !offered(R"({"socialSignIn":["google"]})", 200, "timed out").has_value());

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
