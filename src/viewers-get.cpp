#include "viewers-get.hpp"

#include <QCoreApplication>
#include <QStringList>

static QString tr(const char *text)
{
	return QCoreApplication::translate("ViewersGet", text);
}

// Closed captions, as one of the routes. Chosen while OBS does not stream,
// they reach nobody; sent with most of their letters dropped, they are not
// what was said. Either is said in every form, however short, in fewer
// words from the fourth.
static QString cc_route(const ViewersGetIn &in, int form)
{
	const bool brief = form >= 2, fewer = form >= 3;
	if (in.running && !in.streaming) {
		if (fewer)
			return tr("CC (not yet)");
		return brief ? tr("CC (when OBS streams)") : tr("closed captions (when OBS streams)");
	}
	if (in.running && in.ccDropping) {
		if (fewer)
			return tr("CC (dropping)");
		return brief ? tr("CC (dropping letters)") : tr("closed captions (dropping letters)");
	}
	if (form == 0 && !in.ccLanguage.isEmpty())
		return tr("closed captions (%1)").arg(in.ccLanguage);
	return brief ? tr("CC") : tr("closed captions");
}

// No translator is loaded: one language and several are strings of their own.
static QString link_route(const ViewersGetIn &in, int form)
{
	if (form >= 2)
		return tr("link");
	if (form == 1)
		return tr("viewer link");
	if (in.linkLanguages <= 0)
		return tr("viewer link (any language)");
	if (in.linkLanguages > 1)
		return tr("viewer link (%1 languages)").arg(in.linkLanguages);
	return in.linkLanguage.isEmpty() ? tr("viewer link (1 language)") : tr("viewer link (%1)").arg(in.linkLanguage);
}

// The first link of the line with no route on, in the words of the strip's
// On video button (Dock::fitStrip), which it clicks: in full and in fewer.
static QString scene_link(ViewersGetIn::Scene scene, bool fewer)
{
	switch (scene) {
	case ViewersGetIn::Scene::AddToProgram:
		return fewer ? tr("To Program") : tr("Add to Program");
	case ViewersGetIn::Scene::Show:
		return fewer ? tr("Show") : tr("Show captions");
	case ViewersGetIn::Scene::Add:
		break;
	}
	return fewer ? tr("To scene") : tr("Add to scene");
}

ViewersGet viewers_get(const ViewersGetIn &in)
{
	ViewersGet out;
	out.none = !in.onVideo && !in.cc && !in.link;
	if (out.none) {
		out.warn = in.running;
		const QPair<QString, QString> scene{QStringLiteral("scene"), scene_link(in.scene, false)};
		const QPair<QString, QString> sceneFewer{QStringLiteral("scene"), scene_link(in.scene, true)};
		// As the two chips are marked.
		const QPair<QString, QString> cc{QStringLiteral("cc"), tr("CC")}, link{QStringLiteral("link"), tr("Link")};
		const QList<QPair<QString, QString>> full{scene,
							  {QStringLiteral("cc"), tr("Closed captions")},
							  {QStringLiteral("link"), tr("Viewer link")}};
		// The last fits two lines of the narrowest dock beside Transcript ↗.
		out.forms << ViewersGetForm{tr("Viewers get no captions yet."), full}
			  << ViewersGetForm{tr("Viewers get no captions yet."), {scene, cc, link}}
			  << ViewersGetForm{tr("Viewers get no captions."), {scene, cc, link}}
			  << ViewersGetForm{tr("Viewers get no captions."), {sceneFewer, cc, link}}
			  << ViewersGetForm{tr("No captions."), {sceneFewer, cc, link}};
		return out;
	}
	// In full; without what is in brackets; in the routes' shortest names;
	// with what is wrong with closed captions in fewer words; and, for the
	// narrowest dock, the routes alone.
	for (int form = 0; form < 5; form++) {
		QStringList routes;
		if (in.onVideo)
			routes << (form >= 2 ? tr("video") : tr("on video"));
		if (in.cc)
			routes << cc_route(in, form);
		if (in.link)
			routes << link_route(in, form);
		const QString list = routes.join(QStringLiteral(" · "));
		QString text = (in.running ? tr("Viewers get: %1") : tr("Viewers will get: %1")).arg(list);
		if (form == 4)
			text = list.left(1).toUpper() + list.mid(1);
		// One route alone may read the same in two forms.
		if (out.forms.isEmpty() || out.forms.last().text != text)
			out.forms << ViewersGetForm{text, {}};
	}
	return out;
}
