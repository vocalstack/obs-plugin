#include "scene-sources.hpp"

#include "caption-feeds.hpp"
#include "source-logic.hpp"

#include <obs-module.h>
#include <obs.hpp>
#include <obs-frontend-api.h>
#include <graphics/graphics.h>
#include <plugin-support.h>

#include "third_party/qrcodegen/qrcodegen.h"

#include <QCoreApplication>
#include <QFont>
#include <QHash>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRegularExpression>
#include <QTextDocument>
#include <QTextOption>
#include <QThread>
#include <QTimer>
#include <QtMath>

#include <atomic>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// ---------------------------------------------------------------- the hub

SceneHub *SceneHub::instance()
{
	static SceneHub *hub = nullptr;
	if (!hub) {
		hub = new SceneHub;
		hub->moveToThread(QCoreApplication::instance()->thread());
	}
	return hub;
}

void SceneHub::setFeeds(CaptionFeeds *feeds)
{
	captionFeeds = feeds;
}

CaptionFeeds *SceneHub::feeds() const
{
	return static_cast<CaptionFeeds *>(captionFeeds.data());
}

void SceneHub::setBroadcast(const QString &u, bool isPrivate)
{
	if (u == url && isPrivate == priv)
		return;
	url = u;
	priv = isPrivate;
	emit broadcastChanged();
}

void SceneHub::setListeners(int count)
{
	if (count == listenersNow)
		return;
	listenersNow = count;
	emit listenersChanged();
}

void SceneHub::setSample(const QString &speaker, const QString &words)
{
	if (speaker == sampleWho && words == sampleText)
		return;
	sampleWho = words.isEmpty() ? QString() : speaker;
	sampleText = words;
	emit sampleChanged();
}

// ---------------------------------------------------------------- drawing

// A source's picture, painted on the Qt main thread and uploaded to a
// texture on OBS's graphics thread.
struct Frame {
	std::mutex lock;
	QImage image; // Format_ARGB32: BGRA in memory, as GS_BGRA
	bool dirty = false;
	std::atomic<uint32_t> cx{0}, cy{0};
};

// Lives on the Qt main thread; paints the picture.
class Painter : public QObject {
	Q_OBJECT

public:
	explicit Painter(std::shared_ptr<Frame> f) : frame(std::move(f)) {}

protected:
	void publish(const QImage &image)
	{
		QImage img = image.convertToFormat(QImage::Format_ARGB32);
		frame->cx = uint32_t(img.width());
		frame->cy = uint32_t(img.height());
		std::lock_guard<std::mutex> hold(frame->lock);
		frame->image = std::move(img);
		frame->dirty = true;
	}

	std::shared_ptr<Frame> frame;
};

struct SourceData {
	obs_source_t *source = nullptr;
	std::shared_ptr<Frame> frame = std::make_shared<Frame>();
	QPointer<Painter> painter;
	// The graphics thread's own.
	gs_texture_t *tex = nullptr;
	uint32_t texCx = 0, texCy = 0;
};

static void run_on_main(QObject *target, std::function<void()> fn)
{
	if (!target)
		return;
	QMetaObject::invokeMethod(target, std::move(fn), Qt::QueuedConnection);
}

// A Painter made on whichever thread OBS creates the source on, moved to
// the Qt main thread where it paints.
template<class P> static P *make_painter(SourceData *d)
{
	auto *p = new P(d->frame);
	if (QThread::currentThread() != QCoreApplication::instance()->thread())
		p->moveToThread(QCoreApplication::instance()->thread());
	d->painter = p;
	return p;
}

static void destroy_source(void *data)
{
	auto *d = static_cast<SourceData *>(data);
	if (Painter *p = d->painter.data())
		p->deleteLater();
	if (d->tex) {
		obs_enter_graphics();
		gs_texture_destroy(d->tex);
		obs_leave_graphics();
	}
	delete d;
}

static uint32_t source_width(void *data)
{
	return static_cast<SourceData *>(data)->frame->cx;
}

static uint32_t source_height(void *data)
{
	return static_cast<SourceData *>(data)->frame->cy;
}

static void render_source(void *data, gs_effect_t *)
{
	auto *d = static_cast<SourceData *>(data);
	{
		std::lock_guard<std::mutex> hold(d->frame->lock);
		if (d->frame->dirty) {
			d->frame->dirty = false;
			const QImage &img = d->frame->image;
			const uint32_t w = uint32_t(img.width()), h = uint32_t(img.height());
			if (d->tex && (w != d->texCx || h != d->texCy)) {
				gs_texture_destroy(d->tex);
				d->tex = nullptr;
			}
			if (w && h) {
				const uint8_t *bits = img.constBits();
				if (d->tex)
					gs_texture_set_image(d->tex, bits, uint32_t(img.bytesPerLine()), false);
				else
					d->tex = gs_texture_create(w, h, GS_BGRA, 1, &bits, GS_DYNAMIC);
				d->texCx = w;
				d->texCy = h;
			}
		}
	}
	if (!d->tex)
		return;
	gs_effect_t *effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_technique_t *tech = gs_effect_get_technique(effect, "Draw");
	const bool previous = gs_framebuffer_srgb_enabled();
	gs_enable_framebuffer_srgb(true);
	gs_technique_begin(tech);
	gs_technique_begin_pass(tech, 0);
	gs_effect_set_texture_srgb(gs_effect_get_param_by_name(effect, "image"), d->tex);
	gs_draw_sprite(d->tex, 0, d->texCx, d->texCy);
	gs_technique_end_pass(tech);
	gs_technique_end(tech);
	gs_enable_framebuffer_srgb(previous);
}

// OBS keeps colours as 0xAABBGGRR.
static QColor obs_color(long long c)
{
	return QColor(int(c & 0xff), int((c >> 8) & 0xff), int((c >> 16) & 0xff), int((c >> 24) & 0xff));
}

static const char *T(const char *key)
{
	return obs_module_text(key);
}

// ---------------------------------------------------------------- captions

struct CaptionOptions {
	QString lang;
	QString family = QStringLiteral("Arial");
	int size = 48;
	bool bold = true, italic = false;
	int width = 1280;
	int lines = 2;
	QColor text = Qt::white, background = QColor(10, 12, 41, 190);
	// Who said it, before the words: "off", "names" (a speaker with a name,
	// never a bare "Speaker 2") or "all".
	QString speakers = QStringLiteral("names");
	bool left = false;
	// How long a caption stays after the last words; 0: until the next.
	int hideAfterMs = CAPTION_HIDE_AFTER_S * 1000;
};

static CaptionOptions caption_options(obs_data_t *s)
{
	CaptionOptions o;
	o.lang = QString::fromUtf8(obs_data_get_string(s, "lang"));
	OBSDataAutoRelease font = obs_data_get_obj(s, "font");
	if (font) {
		const QString face = QString::fromUtf8(obs_data_get_string(font, "face"));
		if (!face.isEmpty())
			o.family = face;
		o.size = qBound(12, int(obs_data_get_int(font, "size")), 300);
		const long long flags = obs_data_get_int(font, "flags");
		o.bold = flags & OBS_FONT_BOLD;
		o.italic = flags & OBS_FONT_ITALIC;
	}
	o.width = qBound(200, int(obs_data_get_int(s, "width")), 7680);
	o.lines = qBound(1, int(obs_data_get_int(s, "lines")), 6);
	o.text = obs_color(obs_data_get_int(s, "color") | 0xFF000000LL); // no alpha of its own
	o.background = obs_color(obs_data_get_int(s, "background"));
	o.speakers = QString::fromUtf8(obs_data_get_string(s, "speaker_labels"));
	o.left = QString::fromUtf8(obs_data_get_string(s, "align")) == QLatin1String("left");
	o.hideAfterMs = caption_hide_after_ms(s);
	return o;
}

class CaptionPainter : public Painter {
	Q_OBJECT

public:
	using Painter::Painter;
	~CaptionPainter() override
	{
		if (CaptionFeeds *feeds = SceneHub::instance()->feeds(); feeds && subscribed)
			feeds->release(opt.lang);
	}

	void apply(const CaptionOptions &o)
	{
		if (!sampleConnected) {
			connect(SceneHub::instance(), &SceneHub::sampleChanged, this, [this]() { paint(); });
			sampleConnected = true;
			hide.setSingleShot(true);
			connect(&hide, &QTimer::timeout, this, [this]() {
				speaker.clear();
				text.clear();
				paint();
			});
		}
		CaptionFeeds *feeds = SceneHub::instance()->feeds();
		if (feeds && (!subscribed || o.lang != opt.lang)) {
			if (subscribed)
				feeds->release(opt.lang);
			feeds->acquire(o.lang);
			subscribed = true;
			speaker.clear();
			text.clear();
			hide.stop();
			if (!connected) {
				connect(feeds, &CaptionFeeds::caption, this,
					[this](const QString &lang, const QString &who, const QString &words, bool isName,
					       bool silence) {
						// Silence: Hide after silence is this source's own.
						if (lang != opt.lang || silence)
							return;
						speaker = who;
						named = isName;
						text = words;
						holdCaption();
						paint();
					});
				// A caption kept past the silence (hidden later, or never)
				// still follows what is written again or taken back; it
				// goes when it was going to. At the default it is gone by
				// then, and nothing brings it back.
				connect(feeds, &CaptionFeeds::rewritten, this,
					[this](const QString &lang, const QString &who, const QString &words, bool isName) {
						if (lang != opt.lang || text.isEmpty() ||
						    !caption_outlasts_silence(opt.hideAfterMs))
							return;
						speaker = who;
						named = isName;
						text = words;
						if (text.isEmpty())
							hide.stop();
						paint();
					});
				connected = true;
			}
		}
		const bool held = o.hideAfterMs != opt.hideAfterMs;
		opt = o;
		if (held)
			holdCaption(); // the caption showing, timed afresh
		paint();
	}

private:
	// The caption showing goes after Hide after silence; never when that is 0.
	void holdCaption()
	{
		if (text.isEmpty() || opt.hideAfterMs <= 0)
			hide.stop();
		else
			hide.start(opt.hideAfterMs);
	}

	QString html(const QStringList &words, bool cut, const QString &who, bool isName) const
	{
		QString h;
		const bool label = opt.speakers == QLatin1String("all") ||
				   (opt.speakers == QLatin1String("names") && isName);
		if (label && !who.isEmpty())
			h = QStringLiteral("<span style='color:#55abe5; font-weight:600;'>%1:</span> ").arg(who.toHtmlEscaped());
		return h + (cut ? QStringLiteral("…") : QString()) + words.join(' ').toHtmlEscaped();
	}

	// The canvas is always as big as `lines` lines, so the source keeps its
	// place in the scene; the box behind the words is as big as they are,
	// at the bottom.
	void paint()
	{
		QFont font(opt.family);
		font.setPixelSize(opt.size);
		font.setBold(opt.bold);
		font.setItalic(opt.italic);
		const QFontMetrics fm(font);
		const int pad = qMax(4, opt.size / 3);
		const int height = opt.lines * fm.lineSpacing() + pad * 2;
		QImage img(opt.width, height, QImage::Format_ARGB32_Premultiplied);
		img.fill(Qt::transparent);
		// A sample from the dock (Show sample caption) goes before the
		// feed's words, in every language: it is there to place the box.
		SceneHub *hub = SceneHub::instance();
		const bool sample = !hub->sampleWords().isEmpty();
		const QString &shownText = sample ? hub->sampleWords() : text;
		const QString &who = sample ? hub->sampleSpeaker() : speaker;
		const bool isName = sample ? false : named;
		if (!shownText.isEmpty()) {
			QTextDocument doc;
			doc.setDefaultFont(font);
			doc.setDocumentMargin(0);
			doc.setDefaultStyleSheet(QStringLiteral("body { color: %1; }").arg(opt.text.name()));
			QTextOption to(opt.left ? Qt::AlignLeft : Qt::AlignHCenter);
			to.setWrapMode(QTextOption::WordWrap);
			doc.setDefaultTextOption(to);
			const int maxWidth = opt.width - pad * 2;
			doc.setTextWidth(maxWidth);
			// Older words go first until the lines hold the rest.
			QStringList words = shownText.split(' ', Qt::SkipEmptyParts);
			bool cut = false;
			doc.setHtml(html(words, false, who, isName));
			while (doc.size().height() > (opt.lines + 0.2) * fm.lineSpacing() && words.size() > 1) {
				words.removeFirst();
				cut = true;
				doc.setHtml(html(words, cut, who, isName));
			}
			doc.setTextWidth(qMin<qreal>(maxWidth, doc.idealWidth() + 1));
			const QSizeF size = doc.size();
			QRectF box(0, 0, size.width() + pad * 2, size.height() + pad);
			box.moveBottom(height);
			if (opt.left)
				box.moveLeft(0);
			else
				box.moveLeft((opt.width - box.width()) / 2.0);
			QPainter p(&img);
			p.setRenderHint(QPainter::Antialiasing);
			p.setRenderHint(QPainter::TextAntialiasing);
			if (opt.background.alpha() > 0) {
				QPainterPath path;
				path.addRoundedRect(box, pad * 0.6, pad * 0.6);
				p.fillPath(path, opt.background);
			}
			p.translate(box.left() + pad, box.top() + pad / 2.0);
			doc.drawContents(&p);
		}
		publish(img);
	}

	CaptionOptions opt;
	QString speaker, text;
	bool named = false;
	bool subscribed = false, connected = false, sampleConnected = false;
	// A child, so it moves to the main thread with the painter.
	QTimer hide{this};
};

static void caption_update(void *data, obs_data_t *settings)
{
	auto *d = static_cast<SourceData *>(data);
	const CaptionOptions o = caption_options(settings);
	QPointer<Painter> p = d->painter;
	run_on_main(p, [p, o]() {
		if (auto *cp = qobject_cast<CaptionPainter *>(p.data()))
			cp->apply(o);
	});
}

static void *caption_create(obs_data_t *settings, obs_source_t *source)
{
	migrate_speaker_labels(settings);
	auto *d = new SourceData;
	d->source = source;
	make_painter<CaptionPainter>(d);
	// A size at once, before the first paint: the scene places it.
	const CaptionOptions o = caption_options(settings);
	d->frame->cx = uint32_t(o.width);
	d->frame->cy = uint32_t(captions_height_hint(o.size));
	caption_update(d, settings);
	return d;
}

// The captions' typeface where none was chosen: one every computer of the
// platform has.
static const char *caption_face()
{
#ifdef _WIN32
	return "Arial";
#elif defined(__APPLE__)
	return "Helvetica Neue";
#else
	return "Sans Serif";
#endif
}

static void caption_defaults(obs_data_t *s)
{
	OBSDataAutoRelease font = obs_data_create();
	obs_data_set_default_string(font, "face", caption_face());
	obs_data_set_default_int(font, "size", 48);
	obs_data_set_default_int(font, "flags", OBS_FONT_BOLD);
	obs_data_set_default_obj(s, "font", font);
	obs_data_set_default_string(s, "lang", "");
	obs_data_set_default_int(s, "width", 1280);
	obs_data_set_default_int(s, "lines", 2);
	obs_data_set_default_int(s, "color", 0xFFFFFFFF);
	obs_data_set_default_int(s, "background", 0xBE290C0A); // VocalStack navy at 75 %
	obs_data_set_default_string(s, "speaker_labels", "names");
	obs_data_set_default_string(s, "align", "center");
	obs_data_set_default_int(s, "hide_after", CAPTION_HIDE_AFTER_S);
}

static obs_properties_t *caption_properties(void *data)
{
	auto *d = static_cast<SourceData *>(data);
	obs_properties_t *props = obs_properties_create();
	obs_property_t *lang = obs_properties_add_list(props, "lang", T("VocalStack.Source.Language"), OBS_COMBO_TYPE_LIST,
						       OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(lang, T("VocalStack.Source.AsSpoken"), "");
	const auto langs = SceneHub::instance()->translationLanguages();
	for (const auto &[name, code] : langs)
		obs_property_list_add_string(lang, name.toUtf8().constData(), code.toUtf8().constData());
	if (d && d->source) {
		// The saved language stays choosable while the list is not loaded.
		OBSDataAutoRelease s = obs_source_get_settings(d->source);
		const char *cur = obs_data_get_string(s, "lang");
		bool found = !*cur;
		for (const auto &l : langs)
			found = found || l.second == QString::fromUtf8(cur);
		if (!found)
			obs_property_list_add_string(lang, cur, cur);
	}
	obs_property_set_long_description(lang, T("VocalStack.Source.LanguageNote"));
	obs_properties_add_font(props, "font", T("VocalStack.Source.Font"));
	obs_properties_add_color(props, "color", T("VocalStack.Source.TextColor"));
	obs_properties_add_color_alpha(props, "background", T("VocalStack.Source.Background"));
	obs_properties_add_int(props, "width", T("VocalStack.Source.Width"), 200, 7680, 10);
	obs_properties_add_int_slider(props, "lines", T("VocalStack.Source.Lines"), 1, 6, 1);
	obs_property_t *align = obs_properties_add_list(props, "align", T("VocalStack.Source.Align"), OBS_COMBO_TYPE_LIST,
							OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(align, T("VocalStack.Source.Center"), "center");
	obs_property_list_add_string(align, T("VocalStack.Source.Left"), "left");
	obs_property_t *speakers = obs_properties_add_list(props, "speaker_labels", T("VocalStack.Source.Speakers"),
							   OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(speakers, T("VocalStack.Source.SpeakersOff"), "off");
	obs_property_list_add_string(speakers, T("VocalStack.Source.SpeakersNames"), "names");
	obs_property_list_add_string(speakers, T("VocalStack.Source.SpeakersAll"), "all");
	obs_property_set_long_description(speakers, T("VocalStack.Source.SpeakersNote"));
	obs_property_t *hideAfter = obs_properties_add_int(props, "hide_after", T("VocalStack.Source.HideAfter"), 0,
							   CAPTION_HIDE_AFTER_MAX_S, 1);
	obs_property_int_set_suffix(hideAfter, T("VocalStack.Source.Seconds"));
	obs_property_set_long_description(hideAfter, T("VocalStack.Source.HideAfterNote"));
	obs_properties_add_text(props, "note", T("VocalStack.Source.CaptionsNote"), OBS_TEXT_INFO);
	return props;
}

static const char *caption_name(void *)
{
	return T("VocalStack.CaptionsSource");
}

// ---------------------------------------------------------------- the link

struct LinkOptions {
	QString headline;
	int size = 360;
	bool showListeners = true, light = false;
};

static LinkOptions link_options(obs_data_t *s)
{
	LinkOptions o;
	o.headline = QString::fromUtf8(obs_data_get_string(s, "headline"));
	o.size = qBound(120, int(obs_data_get_int(s, "size")), 2000);
	o.showListeners = obs_data_get_bool(s, "show_listeners");
	o.light = QString::fromUtf8(obs_data_get_string(s, "style")) == QLatin1String("light");
	return o;
}

// The VocalStack logo shipped with the plugin: white for a dark card, dark
// for a light one. Read once.
// A circular flag (flag-icons, pre-cut), by country code: es, fr, br, jp,
// de, in, cn.
static QImage flagImage(const char *code)
{
	static QHash<QString, QImage> cache;
	const QString key = QString::fromLatin1(code);
	auto it = cache.find(key);
	if (it == cache.end())
		it = cache.insert(key, QImage(QStringLiteral(":/vocalstack/flags/%1.png").arg(key)));
	return it.value();
}

static QImage logoImage(bool white)
{
	static QImage cache[2];
	QImage &img = cache[white ? 1 : 0];
	if (img.isNull()) {
		char *path = obs_module_file(white ? "logo-white@2x.png" : "logo@2x.png");
		if (path)
			img.load(QString::fromUtf8(path));
		bfree(path);
	}
	return img;
}

class LinkPainter : public Painter {
	Q_OBJECT

public:
	explicit LinkPainter(std::shared_ptr<Frame> f) : Painter(std::move(f))
	{
		connect(SceneHub::instance(), &SceneHub::broadcastChanged, this, &LinkPainter::paint);
		connect(SceneHub::instance(), &SceneHub::listenersChanged, this, &LinkPainter::paint);
	}

	void apply(const LinkOptions &o)
	{
		opt = o;
		paint();
	}

private:
	// The QR code of `text` on a rounded white plate, centred in `area`:
	// whole-pixel modules drawn without anti-aliasing, so no seams show
	// between them; false when it cannot be encoded.
	static bool drawQr(QPainter &p, const QRect &area, const QString &text, const QColor &ink)
	{
		std::vector<uint8_t> qr(qrcodegen_BUFFER_LEN_MAX), temp(qrcodegen_BUFFER_LEN_MAX);
		if (!qrcodegen_encodeText(text.toUtf8().constData(), temp.data(), qr.data(), qrcodegen_Ecc_MEDIUM,
					  qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true))
			return false;
		const int n = qrcodegen_getSize(qr.data());
		const int quiet = 2;
		const int module = qMax(1, area.width() / (n + 2 * quiet));
		const int side = module * (n + 2 * quiet);
		const QRect box(area.left() + (area.width() - side) / 2, area.top() + (area.height() - side) / 2, side, side);
		QPainterPath plate;
		plate.addRoundedRect(QRectF(box), module * 1.5, module * 1.5);
		p.fillPath(plate, Qt::white);
		QPainterPath modules;
		for (int y = 0; y < n; y++) {
			// Runs of dark modules in a row as one rectangle each.
			for (int x = 0; x < n;) {
				if (!qrcodegen_getModule(qr.data(), x, y)) {
					x++;
					continue;
				}
				int end = x;
				while (end < n && qrcodegen_getModule(qr.data(), end, y))
					end++;
				modules.addRect(box.left() + (x + quiet) * module, box.top() + (y + quiet) * module,
						(end - x) * module, module);
				x = end;
			}
		}
		p.save();
		p.setRenderHint(QPainter::Antialiasing, false);
		p.fillPath(modules, ink);
		p.restore();
		return true;
	}

	// The QR code next to a phone showing what it opens: a language picked,
	// live captions in it, and the translation to listen to. Above them the
	// VocalStack logo (and, while live, how many are listening) and the
	// headline. The link itself is not written out: its length is the
	// person's, and the code carries it.
	void paint()
	{
		SceneHub *hub = SceneHub::instance();
		const QString url = hub->broadcastUrl();
		const qreal S = opt.size;
		const bool light = opt.light;

		const QColor card = light ? QColor(0xFF, 0xFF, 0xFF) : QColor(0x0A, 0x0C, 0x29);
		const QColor fg = light ? QColor(0x0A, 0x0C, 0x29) : QColor(0xFF, 0xFF, 0xFF);
		const QColor muted = light ? QColor(0x5A, 0x60, 0x78) : QColor(0xBE, 0xC4, 0xDC);
		const QColor panel = light ? QColor(0xEE, 0xF0, 0xF6) : QColor(0x1B, 0x1F, 0x4A);
		const QColor line = light ? QColor(0xD5, 0xD9, 0xE6) : QColor(0x34, 0x3A, 0x75);
		const QColor coral = light ? QColor(0xE0, 0x53, 0x3C) : QColor(0xEC, 0x63, 0x4D);
		const QColor screen(0xF4, 0xF5, 0xFA);
		const QColor ink(0x0A, 0x0C, 0x29);

		const qreal pad = S / 12, gap = 0.075 * S, phoneW = 0.5 * S, logoH = S / 9;
		const qreal W = 2 * pad + S + gap + phoneW;

		auto font = [](qreal px, QFont::Weight weight) {
			QFont f;
			f.setPixelSize(qMax(1, qRound(px)));
			f.setWeight(weight);
			return f;
		};
		const QFont headFont = font(qMax<qreal>(10, 0.08 * S), QFont::Bold);
		const QFontMetricsF hm(headFont);
		// How many are listening: a pill at the right of the headline's row
		// (the flags have the logo's). Its room is kept whenever it can show,
		// live or not, so the card does not change when it appears.
		const bool pillRoom = opt.showListeners && !url.isEmpty();
		const QFont countFont = font(qMax<qreal>(9, 0.045 * S), QFont::DemiBold);
		auto pillWidth = [&](const QString &text) {
			return 0.0425 * S + 0.056 * S + QFontMetricsF(countFont).horizontalAdvance(text) + 0.038 * S;
		};
		const qreal pillReserve =
			pillRoom ? pillWidth(QString::fromUtf8(T("VocalStack.Source.Listening")).arg(888)) + 0.04 * S : 0;
		// The headline wraps to two lines at most; the card never widens.
		const qreal headW = W - 2 * pad - pillReserve;
		const bool twoLines = !opt.headline.isEmpty() && hm.horizontalAdvance(opt.headline) > headW;
		qreal bodyY = opt.headline.isEmpty() && !pillRoom ? pad + logoH + 0.07 * S : pad + logoH + 0.22 * S;
		if (twoLines)
			bodyY += hm.lineSpacing();
		const qreal H = bodyY + S + pad;

		QImage img(qCeil(W), qCeil(H), QImage::Format_ARGB32_Premultiplied);
		img.fill(Qt::transparent);
		QPainter p(&img);
		p.setRenderHint(QPainter::Antialiasing);
		p.setRenderHint(QPainter::TextAntialiasing);
		p.setRenderHint(QPainter::SmoothPixmapTransform);

		// 1. The card.
		QPainterPath cardPath;
		cardPath.addRoundedRect(QRectF(0, 0, W, H), pad, pad);
		p.fillPath(cardPath, card);

		// 2. The logo, and how many are listening.
		const QImage logo = logoImage(!light);
		if (!logo.isNull())
			p.drawImage(QRectF(pad, pad, logoH * logo.width() / logo.height(), logoH), logo);
		// Top right, level with the logo: flags, overlapping, the first on
		// top, each cut out of the card by a ring. Any language.
		const qreal D = 0.10 * S, step = 0.72 * D, ring = 0.008 * S;
		static const char *codes[] = {"es", "fr", "br", "jp", "de", "in", "cn"};
		const int count = int(std::size(codes));
		const qreal flagsLeft = W - pad - D - (count - 1) * step;
		{
			const QColor edge = light ? QColor(0, 0, 0, 0x24) : QColor(255, 255, 255, 0x29);
			for (int i = count - 1; i >= 0; i--) {
				const QPointF c(flagsLeft + D / 2 + i * step, pad + logoH / 2);
				p.setPen(Qt::NoPen);
				p.setBrush(card);
				p.drawEllipse(c, D / 2 + ring, D / 2 + ring);
				p.drawImage(QRectF(c.x() - D / 2, c.y() - D / 2, D, D), flagImage(codes[i]));
				p.setPen(QPen(edge, qMax<qreal>(1.0, 0.004 * S)));
				p.setBrush(Qt::NoBrush);
				p.drawEllipse(c, D / 2, D / 2);
			}
		}
		const int n = hub->listeners();
		if (opt.showListeners && n >= 0 && !url.isEmpty()) {
			const QString text = QString::fromUtf8(n == 1 ? T("VocalStack.Source.OneListening")
								      : T("VocalStack.Source.Listening"))
						     .arg(n);
			const qreal h = 0.085 * S;
			const qreal w = pillWidth(text);
			// Right of the headline's row, level with its (first) line.
			const qreal rowMid = pad + logoH + 0.04 * S + 0.07 * S;
			const QRectF pill(W - pad - w, rowMid - h / 2, w, h);
			QPainterPath pp;
			pp.addRoundedRect(pill, h / 2, h / 2);
			p.fillPath(pp, panel);
			const QPointF dot(pill.left() + 0.0425 * S, pill.center().y());
			p.setPen(Qt::NoPen);
			QColor halo = coral;
			halo.setAlpha(0x47);
			p.setBrush(halo);
			p.drawEllipse(dot, 0.026 * S, 0.026 * S);
			p.setBrush(coral);
			p.drawEllipse(dot, 0.013 * S, 0.013 * S);
			p.setFont(countFont);
			p.setPen(fg);
			p.drawText(QRectF(dot.x() + 0.056 * S, pill.top(), w, h), Qt::AlignLeft | Qt::AlignVCenter, text);
		}

		// 3. The headline.
		if (!opt.headline.isEmpty()) {
			p.setFont(headFont);
			p.setPen(fg);
			const QRectF r(pad, pad + logoH + 0.04 * S, headW, 0.14 * S + (twoLines ? hm.lineSpacing() : 0));
			if (!twoLines) {
				p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter, opt.headline);
			} else {
				// Two lines at most, the end of the second elided.
				QStringList words = opt.headline.split(' ', Qt::SkipEmptyParts);
				QString first;
				while (!words.isEmpty()) {
					const QString next = first.isEmpty() ? words.first() : first + ' ' + words.first();
					if (!first.isEmpty() && hm.horizontalAdvance(next) > headW)
						break;
					first = next;
					words.removeFirst();
				}
				const QString second = hm.elidedText(words.join(' '), Qt::ElideRight, headW);
				const qreal top = r.center().y() - hm.lineSpacing();
				p.drawText(QRectF(pad, top, headW, hm.lineSpacing()), Qt::AlignLeft | Qt::AlignVCenter,
					   hm.elidedText(first, Qt::ElideRight, headW));
				p.drawText(QRectF(pad, top + hm.lineSpacing(), headW, hm.lineSpacing()),
					   Qt::AlignLeft | Qt::AlignVCenter, second);
			}
		}

		// 4. The code, or where it will be.
		const QRect qrArea(qRound(pad), qRound(bodyY), qRound(S), qRound(S));
		if (!url.isEmpty() && drawQr(p, qrArea, url, ink)) {
			if (light) {
				const qreal w = qMax<qreal>(1.0, 0.0055 * S);
				const int module = qMax(1, qrArea.width() / (qrcodegenSize(url) + 4));
				const int side = module * (qrcodegenSize(url) + 4);
				const QRectF plate(qrArea.left() + (qrArea.width() - side) / 2, qrArea.top() + (qrArea.height() - side) / 2,
						   side, side);
				p.setPen(QPen(line, w));
				p.setBrush(Qt::NoBrush);
				p.drawRoundedRect(plate.adjusted(w / 2, w / 2, -w / 2, -w / 2), module * 1.5, module * 1.5);
			}
		} else {
			const qreal w = 0.006 * S;
			const QRectF slot = QRectF(qrArea).adjusted(w / 2, w / 2, -w / 2, -w / 2);
			QPen dash(line, w);
			dash.setDashPattern({5.0, 3.33});
			p.setPen(dash);
			p.setBrush(panel);
			p.drawRoundedRect(slot, 0.04 * S, 0.04 * S);
			p.setFont(font(qMax<qreal>(9, 0.05 * S), QFont::Medium));
			p.setPen(muted);
			p.drawText(QRectF(qrArea).adjusted(0.1 * S, 0.1 * S, -0.1 * S, -0.1 * S), Qt::AlignCenter | Qt::TextWordWrap,
				   QString::fromUtf8(T("VocalStack.Source.NoBroadcast")));
		}

		// 5. The chevron from the code to the phone.
		{
			const qreal cx = pad + S + gap / 2, cy = bodyY + S / 2;
			p.setPen(QPen(coral, 0.012 * S, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			p.setBrush(Qt::NoBrush);
			const QPointF pts[3] = {{cx - 0.011 * S, cy - 0.022 * S}, {cx + 0.011 * S, cy}, {cx - 0.011 * S, cy + 0.022 * S}};
			p.drawPolyline(pts, 3);
		}

		// 6. The phone.
		const qreal px = pad + S + gap, py = bodyY;
		{
			const qreal sw = 0.008 * S;
			p.setPen(QPen(line, sw));
			p.setBrush(panel);
			p.drawRoundedRect(QRectF(px, py, phoneW, S).adjusted(sw / 2, sw / 2, -sw / 2, -sw / 2), 0.075 * S, 0.075 * S);
		}
		const qreal sx = px + 0.022 * S, sy = py + 0.022 * S, sW = 0.456 * S, sH = 0.956 * S;
		p.setPen(Qt::NoPen);
		p.setBrush(screen);
		p.drawRoundedRect(QRectF(sx, sy, sW, sH), 0.055 * S, 0.055 * S);
		p.setBrush(ink);
		p.drawRoundedRect(QRectF(px + 0.19 * S, sy + 0.022 * S, 0.12 * S, 0.026 * S), 0.013 * S, 0.013 * S);

		// What the phone shows: a language other than OBS's own.
		const bool french = QString::fromUtf8(obs_get_locale()).startsWith(QLatin1String("es"));
		const QString langName = french ? QStringLiteral("Français") : QStringLiteral("Español");
		const QString earlier = french ? QStringLiteral("Bienvenue !") : QStringLiteral("¡Bienvenidos!");
		const QStringList live = french ? QStringList{QStringLiteral("Aujourd'hui je"), QStringLiteral("vous montre la"),
							       QStringLiteral("scène dans OBS")}
						: QStringList{QStringLiteral("Hoy os enseño"), QStringLiteral("cómo montar la"),
							      QStringLiteral("escena en OBS")};

		const qreal m = 0.04 * S;
		const qreal lx = sx + m, ly = sy + 0.085 * S;
		p.setBrush(coral);
		p.drawRoundedRect(QRectF(lx, ly, 0.30 * S, 0.075 * S), 0.0375 * S, 0.0375 * S);
		{
			// Its flag, on a white ring, at the pill's start.
			const QPointF c(lx + 0.0375 * S, ly + 0.0375 * S);
			p.setBrush(Qt::white);
			p.drawEllipse(c, 0.025 * S + 0.004 * S, 0.025 * S + 0.004 * S);
			p.drawImage(QRectF(c.x() - 0.025 * S, c.y() - 0.025 * S, 0.05 * S, 0.05 * S),
				    flagImage(french ? "fr" : "es"));
		}
		p.setFont(font(0.043 * S, QFont::Bold));
		p.setPen(Qt::white);
		p.drawText(QRectF(lx + 0.075 * S, ly, 0.30 * S, 0.075 * S), Qt::AlignLeft | Qt::AlignVCenter, langName);
		{
			const qreal cx = lx + 0.258 * S, cy = ly + 0.0375 * S;
			p.setPen(QPen(Qt::white, 0.008 * S, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			const QPointF pts[3] = {{cx - 0.012 * S, cy - 0.006 * S}, {cx, cy + 0.006 * S}, {cx + 0.012 * S, cy - 0.006 * S}};
			p.drawPolyline(pts, 3);
		}

		const qreal ah = 0.105 * S, ay = sy + sH - 0.03 * S - ah;
		const qreal T0 = (ly + 0.075 * S + ay) / 2 - 0.1375 * S;
		const qreal rowW = sW - 2 * m, rowH = 0.065 * S;
		QColor faded = ink;
		faded.setAlpha(0x61);
		p.setFont(font(0.05 * S, QFont::DemiBold));
		p.setPen(faded);
		p.drawText(QRectF(sx + m, T0, rowW, rowH), Qt::AlignLeft | Qt::AlignVCenter, earlier);
		p.setFont(font(0.05 * S, QFont::Bold));
		p.setPen(ink);
		for (int i = 0; i < live.size(); i++)
			p.drawText(QRectF(sx + m, T0 + 0.080 * S + i * 0.065 * S, rowW, rowH), Qt::AlignLeft | Qt::AlignVCenter, live[i]);
		p.setPen(Qt::NoPen);
		p.setBrush(coral);
		p.drawRoundedRect(QRectF(sx + m, T0 + 0.275 * S, 0.09 * S, 0.012 * S), 0.006 * S, 0.006 * S);

		// The audio bar: play, and a waveform like the bars in the logo's V.
		p.setBrush(ink);
		p.drawRoundedRect(QRectF(sx + 0.024 * S, ay, sW - 0.048 * S, ah), ah / 2, ah / 2);
		const QPointF play(sx + 0.024 * S + ah / 2, ay + ah / 2);
		p.setBrush(coral);
		p.drawEllipse(play, 0.0378 * S, 0.0378 * S);
		const qreal tr = 0.0189 * S;
		const QPointF tri[3] = {{play.x() - 0.6 * tr, play.y() - tr}, {play.x() + tr, play.y()}, {play.x() - 0.6 * tr, play.y() + tr}};
		p.setBrush(Qt::white);
		p.drawPolygon(tri, 3);
		static const qreal bars[] = {0.025, 0.045, 0.060, 0.035, 0.050, 0.030, 0.042, 0.022};
		const qreal bw = 0.014 * S;
		for (int i = 0; i < 8; i++) {
			const qreal h = bars[i] * S;
			p.drawRoundedRect(QRectF(play.x() + 0.0378 * S + 0.03 * S + i * 0.026 * S, play.y() - h / 2, bw, h), bw / 2,
					  bw / 2);
		}

		p.end();
		publish(img);
	}

	// The QR code's size in modules for `text`, as drawQr encodes it; 0
	// when it cannot be encoded.
	static int qrcodegenSize(const QString &text)
	{
		std::vector<uint8_t> qr(qrcodegen_BUFFER_LEN_MAX), temp(qrcodegen_BUFFER_LEN_MAX);
		if (!qrcodegen_encodeText(text.toUtf8().constData(), temp.data(), qr.data(), qrcodegen_Ecc_MEDIUM,
					  qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true))
			return 0;
		return qrcodegen_getSize(qr.data());
	}

	LinkOptions opt;
};

static void link_update(void *data, obs_data_t *settings)
{
	auto *d = static_cast<SourceData *>(data);
	const LinkOptions o = link_options(settings);
	QPointer<Painter> p = d->painter;
	run_on_main(p, [p, o]() {
		if (auto *lp = qobject_cast<LinkPainter *>(p.data()))
			lp->apply(o);
	});
}

static void *link_create(obs_data_t *settings, obs_source_t *source)
{
	auto *d = new SourceData;
	d->source = source;
	make_painter<LinkPainter>(d);
	const int s = qBound(120, int(obs_data_get_int(settings, "size")), 2000);
	d->frame->cx = uint32_t(s * 1.75);
	d->frame->cy = uint32_t(s * 1.5);
	link_update(d, settings);
	return d;
}

static void link_defaults(obs_data_t *s)
{
	obs_data_set_default_string(s, "headline", T("VocalStack.Source.DefaultHeadline"));
	obs_data_set_default_int(s, "size", 360);
	obs_data_set_default_bool(s, "show_listeners", true);
	obs_data_set_default_string(s, "style", "dark");
}

static obs_properties_t *link_properties(void *)
{
	obs_properties_t *props = obs_properties_create();
	obs_properties_add_text(props, "headline", T("VocalStack.Source.Headline"), OBS_TEXT_DEFAULT);
	obs_properties_add_int(props, "size", T("VocalStack.Source.QrSize"), 120, 2000, 10);
	obs_property_t *style = obs_properties_add_list(props, "style", T("VocalStack.Source.Style"), OBS_COMBO_TYPE_LIST,
							OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(style, T("VocalStack.Source.Dark"), "dark");
	obs_property_list_add_string(style, T("VocalStack.Source.Light"), "light");
	obs_properties_add_bool(props, "show_listeners", T("VocalStack.Source.ShowListeners"));
	obs_properties_add_text(props, "note", T("VocalStack.Source.LinkNote"), OBS_TEXT_INFO);
	return props;
}

static const char *link_name(void *)
{
	return T("VocalStack.LinkSource");
}

// ---------------------------------------------------------------- register

void register_scene_sources()
{
	SceneHub::instance();

	obs_source_info captions = {};
	captions.id = "vocalstack_captions";
	captions.type = OBS_SOURCE_TYPE_INPUT;
	captions.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_SRGB;
	captions.icon_type = OBS_ICON_TYPE_TEXT;
	captions.get_name = caption_name;
	captions.create = caption_create;
	captions.destroy = destroy_source;
	captions.update = caption_update;
	captions.get_defaults = caption_defaults;
	captions.get_properties = caption_properties;
	captions.get_width = source_width;
	captions.get_height = source_height;
	captions.video_render = render_source;
	obs_register_source(&captions);

	obs_source_info link = {};
	link.id = "vocalstack_broadcast_link";
	link.type = OBS_SOURCE_TYPE_INPUT;
	link.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_SRGB;
	link.icon_type = OBS_ICON_TYPE_IMAGE;
	link.get_name = link_name;
	link.create = link_create;
	link.destroy = destroy_source;
	link.update = link_update;
	link.get_defaults = link_defaults;
	link.get_properties = link_properties;
	link.get_width = source_width;
	link.get_height = source_height;
	link.video_render = render_source;
	obs_register_source(&link);
}

#include "scene-sources.moc"

// ---------------------------------------------------------------- in a scene

static const char *CAPTIONS_ID = "vocalstack_captions";
static const char *LINK_ID = "vocalstack_broadcast_link";

// Studio mode with "Duplicate scene" on (OBS's default): the program
// output shows a private copy of the program scene, made at each
// transition, and obs_frontend_get_current_scene gives the original. An
// item added to (or shown in) the original reaches the output only at the
// next transition, so the copy gets the same change, and what viewers see
// is read from the copy. Null when there is no copy (studio mode off,
// duplication off), or while a transition runs.
static obs_source_t *program_output_copy(obs_source_t *programScene)
{
	if (!programScene || !obs_frontend_preview_program_mode_active())
		return nullptr;
	OBSSourceAutoRelease transition = obs_get_output_source(0);
	if (!transition || obs_source_get_type(transition) != OBS_SOURCE_TYPE_TRANSITION)
		return nullptr;
	const float t = obs_transition_get_time(transition);
	if (t > 0.0f && t < 1.0f)
		return nullptr;
	OBSSourceAutoRelease active = obs_transition_get_active_source(transition);
	if (!active || active.Get() == programScene || !obs_scene_from_source(active) || !obs_obj_is_private(active))
		return nullptr;
	// OBS names the copy after the scene.
	if (strcmp(obs_source_get_name(active), obs_source_get_name(programScene)) != 0)
		return nullptr;
	return obs_source_get_ref(active);
}

// The scene viewers see (a reference the caller releases): the copy on the
// program output where there is one, else the program scene. Null with no
// scene.
static obs_source_t *on_air_scene()
{
	OBSSourceAutoRelease scene = obs_frontend_get_current_scene();
	if (!scene)
		return nullptr;
	if (obs_source_t *copy = program_output_copy(scene))
		return copy;
	return obs_source_get_ref(scene);
}

bool captions_in_program_scene()
{
	OBSSourceAutoRelease scene = on_air_scene();
	return scene && scene_shows_captions(scene);
}

bool captions_in_preview_scene()
{
	if (obs_frontend_preview_program_mode_active()) {
		OBSSourceAutoRelease preview = obs_frontend_get_current_preview_scene();
		if (preview)
			return scene_shows_captions(preview);
	}
	return captions_in_program_scene();
}

bool captions_hidden_in_program_scene()
{
	OBSSourceAutoRelease scene = on_air_scene();
	return scene && !scene_shows_captions(scene) && scene_holds_captions(scene);
}

// The caption items On video's switch hid, by the scene it hid them in (its
// source's UUID): turned on again, it shows those, not one the person had
// hidden themselves. Kept until then, or until another scene collection.
static std::map<std::string, std::vector<SceneItemRef>> hiddenBySwitch;

static std::string scene_key(obs_source_t *scene)
{
	const char *uuid = scene ? obs_source_get_uuid(scene) : nullptr;
	return uuid ? uuid : "";
}

static bool hide_and_remember(obs_source_t *scene)
{
	std::vector<SceneItemRef> hidden;
	if (!hide_captions_in_scene(scene, &hidden))
		return false;
	const std::string key = scene_key(scene);
	if (!key.empty() && !hidden.empty()) {
		// A copy on the program output is a new scene at each transition:
		// what was kept for the earlier ones is of no use.
		if (hiddenBySwitch.size() > 32)
			hiddenBySwitch.clear();
		hiddenBySwitch[key] = hidden;
	}
	return true;
}

// The captions `scene` holds shown again where they are: the items the
// switch hid, where any is still there; else the first one the scene has.
// False when it holds none.
static bool show_held_captions(obs_source_t *scene)
{
	const auto kept = hiddenBySwitch.find(scene_key(scene));
	if (kept != hiddenBySwitch.end()) {
		const std::vector<SceneItemRef> items = kept->second;
		hiddenBySwitch.erase(kept);
		if (show_caption_items_in_scene(scene, items) > 0)
			return true;
	}
	return show_captions_in_scene(scene);
}

void forget_hidden_captions()
{
	hiddenBySwitch.clear();
}

bool hide_captions_in_program_scene()
{
	OBSSourceAutoRelease scene = obs_frontend_get_current_scene();
	if (!scene)
		return false;
	// The copy on the program output first: found by the scene's name.
	OBSSourceAutoRelease copy = program_output_copy(scene);
	const bool onAir = copy && hide_and_remember(copy);
	return hide_and_remember(scene) || onAir;
}

// Each VocalStack Captions source in the collection.
static void each_captions_source(const std::function<void(obs_source_t *)> &f)
{
	obs_enum_sources(
		[](void *param, obs_source_t *src) {
			const char *id = obs_source_get_unversioned_id(src);
			if (id && strcmp(id, CAPTIONS_ID) == 0)
				(*static_cast<const std::function<void(obs_source_t *)> *>(param))(src);
			return true;
		},
		const_cast<std::function<void(obs_source_t *)> *>(&f));
}

bool captions_source_exists()
{
	bool any = false;
	each_captions_source([&any](obs_source_t *) { any = true; });
	return any;
}

QList<CaptionsSourceLang> captions_languages()
{
	QList<CaptionsSourceLang> langs;
	each_captions_source([&langs](obs_source_t *src) {
		OBSDataAutoRelease s = obs_source_get_settings(src);
		langs << CaptionsSourceLang{QString::fromUtf8(obs_data_get_string(s, "lang")),
					    obs_data_has_user_value(s, "lang")};
	});
	return langs;
}

static void set_source_language(obs_source_t *src, const QByteArray &code)
{
	OBSDataAutoRelease d = obs_data_create();
	obs_data_set_string(d, "lang", code.constData());
	obs_source_update(src, d);
}

void set_captions_language(const QString &lang)
{
	const QByteArray code = lang.toUtf8();
	each_captions_source([&code](obs_source_t *src) {
		OBSDataAutoRelease s = obs_source_get_settings(src);
		if (obs_data_has_user_value(s, "lang") && code == obs_data_get_string(s, "lang"))
			return;
		set_source_language(src, code);
	});
}

void fill_captions_language(const QString &lang)
{
	const QByteArray code = lang.toUtf8();
	each_captions_source([&code](obs_source_t *src) {
		OBSDataAutoRelease s = obs_source_get_settings(src);
		if (!obs_data_has_user_value(s, "lang"))
			set_source_language(src, code);
	});
}

// Where a new item of a source goes on the canvas (src/source-logic.hpp):
// captions at the bottom centre, the link card in the top right corner.
using Place = ScenePos (*)(uint32_t canvasW, uint32_t canvasH, uint32_t w, uint32_t h);

static void place_item(obs_sceneitem_t *item, obs_source_t *source, Place where)
{
	obs_video_info ovi;
	if (!obs_get_video_info(&ovi))
		return;
	const ScenePos at =
		where(ovi.base_width, ovi.base_height, obs_source_get_width(source), obs_source_get_height(source));
	vec2 pos;
	pos.x = at.x;
	pos.y = at.y;
	obs_sceneitem_set_alignment(item, OBS_ALIGN_LEFT | OBS_ALIGN_TOP);
	obs_sceneitem_set_pos(item, &pos);
}

// `source`'s item directly in `scene`, shown; else a new one, placed.
static bool put_in_scene(obs_scene_t *scene, obs_source_t *source, Place where)
{
	struct Find {
		obs_source_t *source;
		// Held: it is used once the scene is no longer being walked.
		OBSSceneItem item;
	} find{source, nullptr};
	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *it, void *param) {
			auto *f = static_cast<Find *>(param);
			if (obs_sceneitem_get_source(it) != f->source)
				return true;
			f->item = it;
			return false;
		},
		&find);
	if (find.item) {
		obs_sceneitem_set_visible(find.item, true);
		return true;
	}
	obs_sceneitem_t *item = obs_scene_add(scene, source);
	if (!item)
		return false;
	place_item(item, source, where);
	return true;
}

// The collection's own source of a kind, if it has one (a reference the
// caller releases); null when it has none.
static obs_source_t *collection_source(const char *id)
{
	struct Find {
		const char *id;
		obs_source_t *source = nullptr;
	} find{id};
	obs_enum_sources(
		[](void *param, obs_source_t *src) {
			auto *f = static_cast<Find *>(param);
			const char *id = obs_source_get_unversioned_id(src);
			if (id && strcmp(id, f->id) == 0) {
				f->source = obs_source_get_ref(src);
				return false;
			}
			return true;
		},
		&find);
	return find.source;
}

// A name no other source has: OBS finds sources by name.
static QByteArray free_source_name(const char *textKey)
{
	const QString base = QString::fromUtf8(T(textKey));
	QString name = base;
	for (int n = 2;; n++) {
		OBSSourceAutoRelease taken = obs_get_source_by_name(name.toUtf8().constData());
		if (!taken)
			break;
		name = QStringLiteral("%1 %2").arg(base).arg(n);
	}
	return name.toUtf8();
}

bool add_captions_to_scene(const QString &lang)
{
	OBSSourceAutoRelease sceneSource = obs_frontend_get_current_scene();
	obs_scene_t *scene = obs_scene_from_source(sceneSource);
	if (!scene)
		return false;
	OBSSourceAutoRelease copy = program_output_copy(sceneSource);
	// In the scene already, as it is now (hidden, in a group or a nested
	// scene too): shown where it is, never a second on top.
	if (show_held_captions(sceneSource)) {
		// The copy on the program output: the same; one made before the
		// captions were in the scene gets them now.
		if (copy && !show_held_captions(copy)) {
			OBSSourceAutoRelease held = captions_source_in_scene(sceneSource);
			if (obs_scene_t *copyScene = obs_scene_from_source(copy); copyScene && held)
				put_in_scene(copyScene, held, captions_position);
		}
		return true;
	}
	// The collection's own, if it has one: the same captions, not a second.
	obs_source_t *found = collection_source(CAPTIONS_ID);
	if (!found) {
		OBSDataAutoRelease d = obs_data_create();
		obs_data_set_string(d, "lang", lang.toUtf8().constData());
		// Sized to the canvas it goes on (src/source-logic.hpp): on
		// 1920 × 1080, the source's own defaults.
		obs_video_info ovi;
		if (obs_get_video_info(&ovi)) {
			const CaptionsFit fit = captions_fit(ovi.base_width, ovi.base_height);
			OBSDataAutoRelease font = obs_data_create();
			obs_data_set_string(font, "face", caption_face());
			obs_data_set_int(font, "size", fit.fontSize);
			obs_data_set_int(font, "flags", OBS_FONT_BOLD);
			obs_data_set_obj(d, "font", font);
			obs_data_set_int(d, "width", fit.width);
		}
		const QByteArray name = free_source_name("VocalStack.CaptionsSource");
		found = obs_source_create(CAPTIONS_ID, name.constData(), d, nullptr);
	}
	OBSSourceAutoRelease source = found;
	if (!source || !put_in_scene(scene, source, captions_position))
		return false;
	// Studio mode: on the program output now, not at the next transition.
	if (obs_scene_t *copyScene = obs_scene_from_source(copy); copyScene && !show_held_captions(copy))
		put_in_scene(copyScene, source, captions_position);
	return true;
}

bool open_captions_properties()
{
	// Held while its window opens: a reference taken as the scene was
	// walked, not after. The scene viewers see has it (the link to here
	// shows only then).
	OBSSourceAutoRelease scene = on_air_scene();
	OBSSourceAutoRelease source = scene ? captions_source_in_scene(scene) : nullptr;
	if (!source)
		return false;
	obs_frontend_open_source_properties(source);
	return true;
}

bool link_in_program_scene()
{
	OBSSourceAutoRelease scene = on_air_scene();
	return scene && scene_shows_link(scene);
}

bool add_link_to_scene()
{
	OBSSourceAutoRelease sceneSource = obs_frontend_get_current_scene();
	obs_scene_t *scene = obs_scene_from_source(sceneSource);
	if (!scene)
		return false;
	OBSSourceAutoRelease copy = program_output_copy(sceneSource);
	// Hidden where it is (in a group or a nested scene too): shown there,
	// not a second copy on top.
	if (show_link_in_scene(sceneSource)) {
		if (copy)
			show_link_in_scene(copy);
		return true;
	}
	// The collection's own, if it has one: its headline and size are kept.
	obs_source_t *found = collection_source(LINK_ID);
	if (!found) {
		const QByteArray name = free_source_name("VocalStack.LinkSource");
		found = obs_source_create(LINK_ID, name.constData(), nullptr, nullptr);
	}
	OBSSourceAutoRelease source = found;
	if (!source || !put_in_scene(scene, source, link_position))
		return false;
	if (obs_scene_t *copyScene = obs_scene_from_source(copy))
		put_in_scene(copyScene, source, link_position);
	return true;
}
