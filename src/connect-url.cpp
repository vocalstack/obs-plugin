#include "connect-url.hpp"

#include <QJsonArray>
#include <QJsonObject>
#include <QUrlQuery>

bool social_provider_known(const QString &id)
{
	return !social_provider_name(id).isEmpty();
}

QString social_provider_name(const QString &id)
{
	for (const SocialProvider &p : SOCIAL_PROVIDERS)
		if (id == QLatin1String(p.id))
			return QString::fromLatin1(p.name);
	return {};
}

std::optional<QStringList> social_providers_offered(int status, const QJsonDocument &features, const QString &error)
{
	if (!error.isEmpty() || status < 200 || status >= 300 || !features.isObject())
		return std::nullopt;
	const QJsonArray listed = features.object().value("socialSignIn").toArray();
	QStringList ids;
	for (const SocialProvider &p : SOCIAL_PROVIDERS)
		if (listed.contains(QJsonValue(QLatin1String(p.id))))
			ids << QString::fromLatin1(p.id);
	return ids;
}

QUrl connect_url(const QString &appBase, const ConnectLink &link)
{
	QUrlQuery q;
	q.addQueryItem("response_type", "code");
	q.addQueryItem("client_name", link.clientName);
	q.addQueryItem("redirect_uri", link.redirectUri);
	q.addQueryItem("state", link.state);
	q.addQueryItem("code_challenge", link.codeChallenge);
	q.addQueryItem("code_challenge_method", "S256");
	// Record: the plugin starts and stops transcriptions. Account reach: it
	// picks from the account's existing broadcasts.
	q.addQueryItem("scope", "read write recordings:publish");
	q.addQueryItem("reach", "account");
	if (!link.workspaceId.isEmpty())
		q.addQueryItem("workspace", QString::fromLatin1(QUrl::toPercentEncoding(link.workspaceId)));
	if (social_provider_known(link.provider))
		q.addQueryItem("provider", link.provider);
	QUrl url(appBase + "/connect");
	url.setQuery(q);
	return url;
}
