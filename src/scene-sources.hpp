#pragma once

#include <QList>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QStringList>

#include "captions-strip.hpp"

class CaptionFeeds;

// What the plugin's scene sources show, kept on the Qt main thread and set
// by the dock: the chosen broadcast's link, how many follow it, the
// languages captions can be translated into, and where captions come from.
class SceneHub : public QObject {
	Q_OBJECT

public:
	static SceneHub *instance();

	void setFeeds(CaptionFeeds *feeds);
	// Null once the dock is gone (OBS closing), before the sources are.
	CaptionFeeds *feeds() const;

	// The chosen broadcast's link (empty: none chosen), and whether it
	// needs a password.
	void setBroadcast(const QString &url, bool isPrivate);
	QString broadcastUrl() const { return url; }
	bool broadcastPrivate() const { return priv; }
	// People on the link while live; -1 when not live.
	void setListeners(int count);
	int listeners() const { return listenersNow; }
	// (name, code) of every language captions can be translated into.
	void setTranslationLanguages(const QList<QPair<QString, QString>> &languages) { translation = languages; }
	QList<QPair<QString, QString>> translationLanguages() const { return translation; }
	// A sample caption every VocalStack Captions source shows, whatever its
	// language, so the box can be placed and styled before going live;
	// empty words: none.
	void setSample(const QString &speaker, const QString &words);
	QString sampleSpeaker() const { return sampleWho; }
	QString sampleWords() const { return sampleText; }

signals:
	void broadcastChanged();
	void listenersChanged();
	void sampleChanged();

private:
	QPointer<QObject> captionFeeds;
	QString url;
	bool priv = false;
	int listenersNow = -1;
	QList<QPair<QString, QString>> translation;
	QString sampleWho, sampleText;
};

// Whether viewers see VocalStack Captions: a visible "VocalStack Captions"
// source in the scene on OBS's program output (nested scenes and groups
// count). In Studio mode with Duplicate scene that is the copy OBS made of
// the program scene at the last transition, not the scene itself.
bool captions_in_program_scene();
// A VocalStack Captions item in that scene that viewers don't see: its eye
// off, or a hidden group or nested scene around it.
bool captions_hidden_in_program_scene();
// The VocalStack Captions items the program scene shows, hidden where they
// are (their eye off): the source, its place and its look stay, and
// add_captions_to_scene brings the same ones back. In studio mode, off the
// program output at once. False when the scene showed none.
bool hide_captions_in_program_scene();
// The items hidden that way are no longer kept in mind: another scene
// collection is loading.
void forget_hidden_captions();
// Whether the scene collection has a VocalStack Captions source at all, in
// any scene or none.
bool captions_source_exists();
// Puts "VocalStack Captions" on the video (what On video's switch does),
// by the program scene as it is at that moment. Captions the scene holds
// already are shown where they are, in a group or a nested scene too: the
// items hide_captions_in_program_scene hid, where any is still there (not
// one the person hid themselves), else the first one the scene has. A
// scene with none gets the scene collection's captions source, else a new
// one in `lang` ("" as spoken), as wide and its letters as large as the
// canvas asks (src/source-logic.hpp), bottom centre (on an upright canvas,
// two thirds of the way down). In studio mode, on the program output at
// once. False when there is no scene.
bool add_captions_to_scene(const QString &lang = QString());
// OBS's Properties window for the VocalStack Captions source in the scene
// viewers see: its font, colours, width and lines. False when that scene
// has none.
bool open_captions_properties();
// Whether viewers see the "VocalStack Broadcast Link" card: a visible one
// in the program scene. And the card put there, top right, as
// add_captions_to_scene puts the captions: a hidden one shown, the
// collection's own reused, else a new one. False when there is no scene.
bool link_in_program_scene();
bool add_link_to_scene();
// That card hidden where it is, in studio mode off the program output at once;
// add_link_to_scene shows it there again. False when the scene showed none.
bool hide_link_in_program_scene();
// The language of each VocalStack Captions source in the scene collection
// ("" as spoken) and whether anything set it; every one of them set to
// `lang`, live too; those never set given `lang`.
QList<CaptionsSourceLang> captions_languages();
void set_captions_language(const QString &lang);
void fill_captions_language(const QString &lang);

// "VocalStack Captions" and "VocalStack Broadcast Link", added to OBS's
// list of sources. They are in the scene: what they show goes into the
// stream and recordings.
void register_scene_sources();
