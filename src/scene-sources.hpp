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
// source in OBS's program scene (nested scenes and groups count). The
// preview one is the scene shown in the preview: the program scene, or in
// studio mode the scene being prepared.
bool captions_in_program_scene();
bool captions_in_preview_scene();
// A VocalStack Captions item in the program scene that viewers don't see:
// its eye off, or a hidden group or nested scene around it.
bool captions_hidden_in_program_scene();
// That hidden item shown, where it is (in a group or nested scene too),
// with the groups and nested-scene items around it. False when the program
// scene holds none.
bool show_captions_in_program_scene();
// Puts "VocalStack Captions" in the program scene, bottom centre (on an
// upright canvas, two thirds of the way down): the one already in this
// scene collection, else a new one in `lang` ("" as spoken), as wide and
// its letters as large as the canvas asks (src/source-logic.hpp). In
// studio mode, on the program output at once. False when there is no
// scene.
bool add_captions_to_scene(const QString &lang = QString());
// OBS's Properties window for the VocalStack Captions source in the
// program scene (in studio mode, else the one in the scene being
// prepared): its font, colours, width and lines. False when neither scene
// has one.
bool open_captions_properties();
// Whether viewers see the "VocalStack Broadcast Link" card: a visible one
// in the program scene. And the card put there, top right, as
// add_captions_to_scene puts the captions: a hidden one shown, the
// collection's own reused, else a new one. False when there is no scene.
bool link_in_program_scene();
bool add_link_to_scene();
// The language of each VocalStack Captions source in the scene collection
// ("" as spoken) and whether anything set it; every one of them set to
// `lang`, live too; those never set given `lang`.
QList<CaptionsSourceLang> captions_languages();
void set_captions_language(const QString &lang);
void fill_captions_language(const QString &lang);

// "VocalStack Captions" and "VocalStack Broadcast Link", added to OBS's
// list of sources. Unlike the overlay on the preview, these are in the
// scene: what they show goes into the stream and recordings.
void register_scene_sources();
