#pragma once

#include <QJsonDocument>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

// The accounts the Connect page signs in with at once: with
// `provider=<id>` and the browser signed out of VocalStack, it goes
// straight to that account's sign-in, then on to the consent screen.
struct SocialProvider {
	const char *id;
	const char *name;
};
inline constexpr SocialProvider SOCIAL_PROVIDERS[] = {
	{"google", "Google"}, {"apple", "Apple"}, {"microsoft", "Microsoft"}, {"github", "GitHub"}};

bool social_provider_known(const QString &id);
// "Google" for "google"; empty for an id not in SOCIAL_PROVIDERS.
QString social_provider_name(const QString &id);

std::optional<QStringList> social_providers_offered(int status, const QJsonDocument &features, const QString &error);

// What ConnectLogin asks the Connect page for. `workspaceId` and
// `provider` may be empty; a provider not in SOCIAL_PROVIDERS is left out.
struct ConnectLink {
	QString clientName, redirectUri, state, codeChallenge, workspaceId, provider;
};

// `<appBase>/connect?…`
QUrl connect_url(const QString &appBase, const ConnectLink &link);
