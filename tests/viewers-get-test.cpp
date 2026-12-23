// The line under Start (src/viewers-get.cpp): what viewers get by each
// route, in every form the dock's width may ask for. Run with tests/run.sh.
#include "../src/viewers-get.hpp"

#include <QStringList>
#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

// The forms' words, longest first.
static void forms(const ViewersGet &line, const QStringList &want)
{
	QStringList got;
	for (const ViewersGetForm &f : line.forms)
		got << f.text;
	const bool ok = got == want;
	std::printf("%s \"%s\"\n", ok ? "ok  " : "FAIL", got.join(QStringLiteral("\" / \"")).toUtf8().constData());
	if (!ok) {
		std::printf("     want \"%s\"\n", want.join(QStringLiteral("\" / \"")).toUtf8().constData());
		failures++;
	}
}

static QStringList links(const ViewersGetForm &f)
{
	QStringList out;
	for (const auto &[which, words] : f.links)
		out << which + QLatin1Char('=') + words;
	return out;
}

int main()
{
	// Every route, before captions run.
	ViewersGetIn all;
	all.onVideo = true;
	all.cc = true;
	all.ccLanguage = QStringLiteral("English");
	all.link = true;
	all.linkLanguages = 3;
	ViewersGet line = viewers_get(all);
	check("routes on: no links, no warning", !line.none && !line.warn && line.forms.first().links.isEmpty());
	forms(line, {"Viewers will get: on video · closed captions (English) · viewer link (3 languages)",
		     "Viewers will get: on video · closed captions · viewer link", "Viewers will get: video · CC · link",
		     "Video · CC · link"});

	// While they run, and OBS streams.
	all.running = true;
	all.streaming = true;
	forms(viewers_get(all), {"Viewers get: on video · closed captions (English) · viewer link (3 languages)",
				 "Viewers get: on video · closed captions · viewer link", "Viewers get: video · CC · link",
				 "Video · CC · link"});

	// Closed captions chosen, OBS not streaming: said in every form, in
	// fewer words in the last two.
	all.streaming = false;
	forms(viewers_get(all),
	      {"Viewers get: on video · closed captions (when OBS streams) · viewer link (3 languages)",
	       "Viewers get: on video · closed captions (when OBS streams) · viewer link",
	       "Viewers get: video · CC (when OBS streams) · link", "Viewers get: video · CC (not yet) · link",
	       "Video · CC (not yet) · link"});
	// Before captions run it is a promise either way.
	all.running = false;
	check("before captions run, not streaming: the language",
	      viewers_get(all).forms.first().text ==
		      "Viewers will get: on video · closed captions (English) · viewer link (3 languages)");

	// Closed captions dropping most of their letters, while they are sent:
	// said in place of the language, in every form.
	ViewersGetIn dropping = all;
	dropping.running = true;
	dropping.streaming = true;
	dropping.ccDropping = true;
	forms(viewers_get(dropping),
	      {"Viewers get: on video · closed captions (dropping letters) · viewer link (3 languages)",
	       "Viewers get: on video · closed captions (dropping letters) · viewer link",
	       "Viewers get: video · CC (dropping letters) · link", "Viewers get: video · CC (dropping) · link",
	       "Video · CC (dropping) · link"});
	for (const ViewersGetForm &f : viewers_get(dropping).forms)
		check("dropping: no form says closed captions without it", f.text.contains("(dropping"));
	// Nothing is sent while OBS does not stream: that is what is said then.
	dropping.streaming = false;
	check("dropping, OBS not streaming: when OBS streams",
	      viewers_get(dropping).forms.first().text ==
		      "Viewers get: on video · closed captions (when OBS streams) · viewer link (3 languages)");
	// Before captions run nothing is dropped yet.
	dropping.streaming = true;
	dropping.running = false;
	check("dropping, before captions run: the language",
	      viewers_get(dropping).forms.first().text ==
		      "Viewers will get: on video · closed captions (English) · viewer link (3 languages)");
	// Closed captions off: nothing of theirs is said.
	ViewersGetIn offDropping;
	offDropping.onVideo = true;
	offDropping.running = true;
	offDropping.streaming = true;
	offDropping.ccDropping = true;
	forms(viewers_get(offDropping), {"Viewers get: on video", "Viewers get: video", "Video"});

	// One route at a time.
	ViewersGetIn video;
	video.onVideo = true;
	forms(viewers_get(video), {"Viewers will get: on video", "Viewers will get: video", "Video"});
	video.running = true;
	forms(viewers_get(video), {"Viewers get: on video", "Viewers get: video", "Video"});

	ViewersGetIn cc;
	cc.cc = true;
	cc.ccLanguage = QStringLiteral("Portuguese (Brazil)");
	cc.running = true;
	cc.streaming = true;
	forms(viewers_get(cc), {"Viewers get: closed captions (Portuguese (Brazil))", "Viewers get: closed captions",
				"Viewers get: CC", "CC"});
	cc.ccDropping = true;
	forms(viewers_get(cc), {"Viewers get: closed captions (dropping letters)", "Viewers get: CC (dropping letters)",
				"Viewers get: CC (dropping)", "CC (dropping)"});
	cc.ccDropping = false;
	cc.streaming = false;
	forms(viewers_get(cc), {"Viewers get: closed captions (when OBS streams)", "Viewers get: CC (when OBS streams)",
				"Viewers get: CC (not yet)", "CC (not yet)"});
	cc.ccLanguage.clear();
	cc.streaming = true;
	forms(viewers_get(cc), {"Viewers get: closed captions", "Viewers get: CC", "CC"});

	// The viewer link: several languages, one by its name, a broadcast's any.
	ViewersGetIn link;
	link.link = true;
	link.linkLanguages = 3;
	forms(viewers_get(link), {"Viewers will get: viewer link (3 languages)", "Viewers will get: viewer link",
				  "Viewers will get: link", "Link"});
	link.linkLanguages = 10;
	check("ten languages", viewers_get(link).forms.first().text == "Viewers will get: viewer link (10 languages)");
	link.linkLanguages = 1;
	link.linkLanguage = QStringLiteral("Spanish");
	check("one language, by name", viewers_get(link).forms.first().text == "Viewers will get: viewer link (Spanish)");
	link.linkLanguage.clear();
	check("one language, no name", viewers_get(link).forms.first().text == "Viewers will get: viewer link (1 language)");
	link.linkLanguages = 0;
	link.running = true;
	forms(viewers_get(link), {"Viewers get: viewer link (any language)", "Viewers get: viewer link", "Viewers get: link",
				  "Link"});

	// No route on: the same words before and while captions run, a warning
	// only while they run, and what turns each route on.
	ViewersGetIn none;
	line = viewers_get(none);
	check("none, before captions run: no warning", line.none && !line.warn);
	const QStringList noneForms{"Viewers get no captions yet.", "Viewers get no captions yet.", "Viewers get no captions.",
				    "Viewers get no captions.", "No captions."};
	forms(line, noneForms);
	check("none: the three links, in full",
	      links(line.forms[0]) == (QStringList{"scene=Add to scene", "cc=Closed captions", "link=Viewer link"}));
	check("none: the links as the chips are marked",
	      links(line.forms[1]) == (QStringList{"scene=Add to scene", "cc=CC", "link=Link"}) &&
		      links(line.forms[2]) == links(line.forms[1]));
	check("none: the first link in fewer words, for the narrowest dock",
	      links(line.forms[3]) == (QStringList{"scene=To scene", "cc=CC", "link=Link"}) &&
		      links(line.forms[4]) == links(line.forms[3]));
	none.running = true;
	line = viewers_get(none);
	check("none, while captions run: a warning", line.none && line.warn);
	forms(line, noneForms);
	// OBS streaming changes nothing while closed captions are off.
	none.streaming = true;
	check("none, streaming: still none", viewers_get(none).none);

	// The first link does what On video's button does now, in its words:
	// in Studio mode it adds to the Program scene; captions hidden in the
	// scene are shown.
	ViewersGetIn studio;
	studio.scene = ViewersGetIn::Scene::AddToProgram;
	line = viewers_get(studio);
	forms(line, noneForms);
	check("none, Studio mode: Add to Program",
	      links(line.forms[0]) == (QStringList{"scene=Add to Program", "cc=Closed captions", "link=Viewer link"}) &&
		      links(line.forms[1]) == (QStringList{"scene=Add to Program", "cc=CC", "link=Link"}) &&
		      links(line.forms[2]) == links(line.forms[1]));
	check("  in fewer words: To Program", links(line.forms[3]) == (QStringList{"scene=To Program", "cc=CC", "link=Link"}) &&
						      links(line.forms[4]) == links(line.forms[3]));
	ViewersGetIn hidden;
	hidden.scene = ViewersGetIn::Scene::Show;
	line = viewers_get(hidden);
	check("none, captions hidden in the scene: Show captions",
	      links(line.forms[0]) == (QStringList{"scene=Show captions", "cc=Closed captions", "link=Viewer link"}) &&
		      links(line.forms[2]) == (QStringList{"scene=Show captions", "cc=CC", "link=Link"}));
	check("  in fewer words: Show", links(line.forms[4]) == (QStringList{"scene=Show", "cc=CC", "link=Link"}));
	// With a route on there is no such link, whatever the button does.
	studio.onVideo = true;
	check("a route on: no links in Studio mode either", viewers_get(studio).forms.first().links.isEmpty());

	// Each form is no longer than the one before.
	all.running = true;
	all.streaming = false;
	dropping.running = true;
	for (const ViewersGetIn &in : {all, dropping, video, cc, link, none, studio, hidden}) {
		const ViewersGet l = viewers_get(in);
		bool shorter = !l.forms.isEmpty();
		for (int i = 1; i < l.forms.size(); i++) {
			int before = int(l.forms[i - 1].text.size()), now = int(l.forms[i].text.size());
			for (const auto &pair : l.forms[i - 1].links)
				before += int(pair.second.size());
			for (const auto &pair : l.forms[i].links)
				now += int(pair.second.size());
			shorter = shorter && now < before;
		}
		check("each form shorter than the one before", shorter);
	}

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
