#include "caption-plan.hpp"

#include "cc608.hpp"

#include <QJsonObject>

const char *const PLAYER_LINK_LABEL = "OBS player";

const char *const CC_OFF = "__off__";

bool CcChoice::chosen(const QString &code) const
{
	return !code.isEmpty() && code != QLatin1String(CC_OFF) && (code == ccDefault || extras.contains(code));
}

CcChoice cc_choice(bool on, const QString &ccDefault, const QStringList &languages)
{
	CcChoice c;
	if (!on)
		return c;
	c.ccDefault = ccDefault;
	for (const QString &code : languages)
		if (code != ccDefault && code != QLatin1String(CC_OFF) && !c.extras.contains(code))
			c.extras << code;
	return c;
}

QStringList cc_languages(const CcChoice &c)
{
	QStringList out;
	if (!c.off())
		out << c.ccDefault;
	for (const QString &code : c.extras)
		if (!out.contains(code))
			out << code;
	return out;
}

QStringList legacy_link_languages(const CcChoice &legacy, bool playerLink, const QString &spoken)
{
	QStringList out = legacy.extras;
	if (playerLink && out.isEmpty() && !legacy.off() && legacy.ccDefault.isEmpty() && !spoken.isEmpty() &&
	    cc_support(spoken) == CcSupport::None)
		out << spoken;
	return out;
}

QString legacy_cc_default(bool on, const QStringList &chosen, const QString &spoken)
{
	if (!on)
		return QString::fromLatin1(CC_OFF);
	for (const QString &code : chosen) {
		const QString resolved = code.isEmpty() ? spoken : code;
		if (resolved.isEmpty() || cc_support(resolved) != CcSupport::None)
			return code;
	}
	return QString::fromLatin1(CC_OFF);
}

bool cc_can_default(const QString &code)
{
	return code.isEmpty() || code == QLatin1String(CC_OFF) || cc_support(code) != CcSupport::None;
}

CcChoice cc_set(const CcChoice &c, const QString &code)
{
	if (!cc_can_default(code))
		return c;
	CcChoice out = c;
	out.ccDefault = code;
	return out;
}

CcChoice link_set(const CcChoice &c, const QStringList &codes)
{
	CcChoice out = c;
	out.extras.clear();
	for (const QString &code : codes) {
		if (code == QLatin1String(CC_OFF) || out.extras.contains(code))
			continue;
		if (code.isEmpty() && !c.extras.contains(code))
			continue;
		out.extras << code;
	}
	return out;
}

CaptionPlan plan_captions(const CcChoice &choice, const QString &spoken)
{
	CaptionPlan p;
	auto resolve = [&spoken](const QString &code) { return code.isEmpty() ? spoken : code; };
	if (!choice.off()) {
		const QString resolved = resolve(choice.ccDefault);
		const CcSupport support = resolved.isEmpty() ? CcSupport::Full : cc_support(resolved);
		if (support == CcSupport::None) {
			p.cantShow << resolved;
		} else {
			p.cc = true;
			p.ccLanguage = choice.ccDefault;
			if (support == CcSupport::Partial)
				p.dropsLetters << resolved;
		}
	}
	for (const QString &code : choice.extras) {
		// As spoken among the link's languages (from earlier versions)
		// adds nothing where no spoken language is set, or where closed
		// captions carry that language already. A language chosen for the
		// link is on it whatever closed captions carry.
		if (code.isEmpty()) {
			const QString resolved = resolve(code);
			if (resolved.isEmpty() || (p.cc && resolved == resolve(p.ccLanguage)))
				continue;
		}
		if (!p.extras.contains(code))
			p.extras << code;
	}
	p.several = p.cc && !p.extras.isEmpty();
	return p;
}

QString cc_heard_cant_show(const CcChoice &choice, const QString &set, const QString &heard, bool running)
{
	if (!running || !set.isEmpty() || heard.isEmpty() || choice.off() || !choice.ccDefault.isEmpty())
		return QString();
	return cc_support(heard) == CcSupport::None ? heard : QString();
}

bool place_captions_at_first_start(const FirstStart &first)
{
	return first.byHand && !first.placed && !first.sourceExists && !first.closedCaptions && !first.viewerLink &&
	       !first.broadcast;
}

StreamService stream_service(const QString &name, const QString &server)
{
	// The server's host, with or without a scheme before it: what stands
	// before the first slash, less a login and a port.
	QString host = server.trimmed().toLower();
	const int scheme = int(host.indexOf(QLatin1String("://")));
	if (scheme >= 0)
		host.remove(0, scheme + 3);
	host = host.section(QLatin1Char('/'), 0, 0).section(QLatin1Char('@'), -1).section(QLatin1Char(':'), 0, 0);
	// The domain itself or a host under it ("a.rtmp.youtube.com"), not a
	// name that only ends alike.
	auto on = [&host](const char *domain) {
		return host == QLatin1String(domain) || host.endsWith(QLatin1Char('.') + QLatin1String(domain));
	};
	if (name.contains(QLatin1String("youtube"), Qt::CaseInsensitive) || on("youtube.com"))
		return StreamService::YouTube;
	if (name.contains(QLatin1String("twitch"), Qt::CaseInsensitive) || on("twitch.tv"))
		return StreamService::Twitch;
	return StreamService::Other;
}

CcNote cc_note(const CcChoice &choice, const CaptionPlan &plan, bool dropping, bool streaming,
	       StreamService service)
{
	if (choice.off())
		return CcNote::None;
	if (!plan.cc)
		return CcNote::CantShow;
	if (dropping)
		return CcNote::Dropping;
	if (!plan.dropsLetters.isEmpty())
		return CcNote::DropsLetters;
	if (!streaming)
		return CcNote::NotStreaming;
	return cc_how(service);
}

CcNote cc_how(StreamService service)
{
	return service == StreamService::YouTube  ? CcNote::HowYouTube
	       : service == StreamService::Twitch ? CcNote::HowTwitch
						  : CcNote::HowViewers;
}

LinkPick link_pick_from(const LinkSettings &s)
{
	LinkPick p;
	if (!s.broadcastId.isEmpty()) {
		p.kind = LinkPick::Broadcast;
		p.broadcastId = s.broadcastId;
	}
	return p;
}

LinkSettings apply_link_pick(const LinkSettings &now, bool onLink, const LinkPick &pick)
{
	if (!onLink)
		return now;
	LinkSettings out;
	if (pick.kind == LinkPick::Broadcast) {
		// A broadcast with no id is no choice.
		if (pick.broadcastId.isEmpty())
			return now;
		out.broadcastId = pick.broadcastId;
		return out;
	}
	out.playerLink = true;
	return out;
}

LinkState link_state(bool onLink, const LinkSettings &s)
{
	if (!onLink)
		return LinkState::Nothing;
	if (!s.broadcastId.isEmpty())
		return LinkState::Broadcast;
	return s.playerLink ? LinkState::StreamLink : LinkState::Unchosen;
}

QString share_link_url(const QJsonObject &link, bool video, const QString &videoBase)
{
	const QString code = link.value("code").toString();
	if (video) {
		if (code.isEmpty())
			return QString();
		QString b = videoBase;
		while (b.endsWith(QLatin1Char('/')))
			b.chop(1);
		return b + QLatin1Char('/') + code;
	}
	const QString url = link.value("url").toString();
	if (!url.isEmpty() || code.isEmpty())
		return url;
	return QStringLiteral("https://share.vocalstack.com/") + code;
}

QJsonObject find_player_link(const QJsonArray &links)
{
	QJsonObject found;
	for (const QJsonValue v : links) {
		const QJsonObject o = v.toObject();
		if (o.value("label").toString() != QLatin1String(PLAYER_LINK_LABEL) || o.value("code").toString().isEmpty())
			continue;
		// ISO 8601 times compare as text.
		if (found.isEmpty() || o.value("createdAt").toString() > found.value("createdAt").toString())
			found = o;
	}
	return found;
}

QJsonArray share_links_in(const QJsonDocument &doc)
{
	if (doc.isArray())
		return doc.array();
	const QJsonObject o = doc.object();
	for (const char *key : {"links", "shareLinks", "data", "items"})
		if (o.value(key).isArray())
			return o.value(key).toArray();
	return QJsonArray();
}
