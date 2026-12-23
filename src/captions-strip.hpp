#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <algorithm>

// On video, the first row of the dock's OUTPUT panel, and its Translate:
// what they say and do. Pure: no widgets, no OBS
// (tests/captions-strip-test.cpp).

// ------------------------------------------------------------- Translate

// On video's Translate: the language the VocalStack Captions sources show
// ("" as spoken). With no source, the choice; sources that disagree are
// Mixed.
struct TranslateShown {
	QString lang;
	bool mixed = false;
	// The sources agree (at least one): `lang` is theirs.
	bool fromSources = false;
};

inline TranslateShown translate_shown(const QStringList &sources, const QString &choice)
{
	TranslateShown t;
	if (sources.isEmpty()) {
		t.lang = choice;
		return t;
	}
	for (const QString &lang : sources)
		if (lang != sources.first()) {
			t.mixed = true;
			return t;
		}
	t.lang = sources.first();
	t.fromSources = true;
	return t;
}

// One VocalStack Captions source's language, and whether anything set it
// (Properties, Translate, On video's switch). One added from OBS's Add Source
// menu has never been set: it takes Translate's language. One the scene
// collection brought (1.2.18's Add to scene saved none) shows as spoken,
// and is set so: see TranslateEvent::Loaded.
struct CaptionsSourceLang {
	QString lang;
	bool set = true;
};

// What Translate is set to, apart from what VocalStack allows: a refused
// language stays the choice (the sources keep it, a source added takes it)
// while this transcription shows as spoken.
struct TranslateState {
	QString choice;
	// Refused this transcription: the chip says "showing as spoken".
	QString refused;
	// The set sources' languages at the last look, sorted: a change there
	// is a source changed in Properties, added or removed, or another
	// scene collection.
	QStringList sources;
	bool looked = false;
	// The scene collection has loaded, and the sources it brought were
	// set: a source never set from now on is a new one.
	bool loaded = false;
};

enum class TranslateEvent {
	// The sources read again (every second, and after a change).
	Look,
	// A scene collection about to load (another chosen, or OBS closing):
	// its sources are not new ones.
	Loading,
	// A scene collection loaded (OBS started, another chosen): the
	// sources never set keep showing as spoken, now set to it.
	Loaded,
	// A language picked in Translate.
	Pick,
	// VocalStack refused a language (for any feed: the CC button's too).
	Refused,
	// Start (Starting) and Stop (back to idle).
	Starting,
	Stopped,
};

struct TranslateStep {
	TranslateState state;
	// Sources never set take state.choice.
	bool fillUnset = false;
	// Sources never set are set to as spoken ("").
	bool keepUnset = false;
	// Every source set to state.choice.
	bool setSources = false;
	// The session asks for state.choice (My preview's feed, saved).
	bool ask = false;
	bool choiceChanged = false;
};

// The languages the sources show once those never set have theirs: the
// choice for a new one, as spoken for one the collection brought.
inline QStringList translate_source_langs(const QList<CaptionsSourceLang> &sources, const TranslateState &state)
{
	QStringList langs;
	for (const CaptionsSourceLang &s : sources)
		langs << (s.set ? s.lang : state.loaded ? state.choice : QString());
	return langs;
}

// One step: the state before, the sources now, the language the session
// asks for now (it drops a refused one by itself), what happened (with
// `lang` for Pick and Refused).
inline TranslateStep translate_step(const TranslateState &prev, const QList<CaptionsSourceLang> &sources,
				    const QString &asking, TranslateEvent ev, const QString &lang = QString())
{
	TranslateStep r;
	r.state = prev;
	TranslateState &s = r.state;
	auto choose = [&r, &s, &asking](const QString &l) {
		r.choiceChanged = l != s.choice;
		if (r.choiceChanged)
			s.refused.clear();
		s.choice = l;
		r.ask = asking != l;
	};
	switch (ev) {
	case TranslateEvent::Loading:
		s.loaded = false;
		break;
	case TranslateEvent::Look:
	case TranslateEvent::Loaded: {
		// Until the collection has loaded, and as it loads, a source
		// never set is one it brought: as spoken, as it shows.
		const bool brought = ev == TranslateEvent::Loaded || !s.loaded;
		QStringList set;
		bool unset = false;
		for (const CaptionsSourceLang &src : sources) {
			if (src.set)
				set << src.lang;
			else if (brought)
				set << QString();
			else
				unset = true;
		}
		if (ev == TranslateEvent::Loaded) {
			r.keepUnset = std::any_of(sources.begin(), sources.end(),
						  [](const CaptionsSourceLang &x) { return !x.set; });
			s.loaded = true;
		}
		std::sort(set.begin(), set.end());
		// Sources changed and agreeing on another language: theirs. A
		// new source never set, none, or sources that disagree leave
		// the choice as it was.
		if (!s.looked || set != s.sources) {
			const TranslateShown t = translate_shown(set, s.choice);
			if (t.fromSources && t.lang != s.choice)
				choose(t.lang);
		}
		if (unset) {
			r.fillUnset = true;
			for (const CaptionsSourceLang &src : sources)
				if (!src.set)
					set << s.choice;
			std::sort(set.begin(), set.end());
		}
		s.sources = set;
		s.looked = true;
		break;
	}
	case TranslateEvent::Pick: {
		choose(lang);
		s.refused.clear();
		r.setSources = !sources.isEmpty();
		s.sources = QStringList();
		for (int i = 0; i < sources.size(); i++)
			s.sources << lang;
		s.looked = true;
		break;
	}
	case TranslateEvent::Refused: {
		// Only the language Translate shows: the CC button's feeds are
		// the same feeds, and theirs isn't Translate's.
		const TranslateShown t = translate_shown(translate_source_langs(sources, s), s.choice);
		if (!lang.isEmpty() && !t.mixed && t.lang == lang)
			s.refused = lang;
		break;
	}
	case TranslateEvent::Starting:
	case TranslateEvent::Stopped:
		// Asked for afresh; idle shows nothing to refuse.
		s.refused.clear();
		r.ask = asking != s.choice;
		break;
	}
	return r;
}

// "showing as spoken" after what the chip shows.
inline bool translate_refusal_shown(const TranslateState &s, const TranslateShown &shown)
{
	return !s.refused.isEmpty() && !shown.mixed && shown.lang == s.refused;
}

// The CC button follows Translate only when it carried the language
// Translate had: an actual translated language, not Off or As spoken.
inline bool cc_follows_translate(bool ccOff, const QString &ccDefault, const QString &was, const QString &now)
{
	return !ccOff && !was.isEmpty() && ccDefault == was && now != was;
}

// -------------------------------------------------------------- On video

// On video: what its switch does when it is off (`action`; InScene: it is
// on). That captions run with none on the video, the switch being off says
// by itself.
struct OnVideoIn {
	// Viewers see the captions: an item of them in the scene on the
	// program output, its eye on.
	bool inProgram = false;
	// A captions item in that scene, its eye (or a group's) off.
	bool hiddenInProgram = false;
	bool studio = false;
};

struct OnVideoView {
	enum class Action { InScene, Add, AddToProgram, Show };
	Action action = Action::Add;
};

inline OnVideoView on_video_view(const OnVideoIn &in)
{
	OnVideoView v;
	using A = OnVideoView::Action;
	v.action = in.inProgram ? A::InScene : in.hiddenInProgram ? A::Show : in.studio ? A::AddToProgram : A::Add;
	return v;
}
