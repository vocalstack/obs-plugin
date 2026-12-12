#include "captions-guide.hpp"
#include "ui.hpp"

#include <QAbstractButton>
#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QtMath>

#include <cmath>

namespace ui {

// ---------------------------------------------------------------------------
// Every word the guide shows, in one place.
// ---------------------------------------------------------------------------

struct CaptionsGuideCopy {
	Q_DECLARE_TR_FUNCTIONS(CaptionsGuide)

public:
	struct Kind {
		QString name, headline, body, whoSees, bestFor;
		// Small print under the card; may be empty.
		QString note;
	};
	QString title, intro;
	struct {
		QString obs, stream, recording, preview, onlyYou, cloud, phone, audio, link, cc;
		// What a screen reader says for the picture.
		QString description;
	} diagram;
	Kind onVideo, cc, preview, link;
	struct {
		QString whoSees, bestFor;
	} labels;
	QString tip, tipLabel;
	struct {
		QString close, closeX;
	} button;

	static CaptionsGuideCopy get()
	{
		CaptionsGuideCopy c;
		c.title = tr("How captions work");
		c.intro = tr("You can show captions in four places. Each one reaches different people.");

		c.diagram.obs = tr("OBS Studio");
		c.diagram.stream = tr("Your stream");
		c.diagram.recording = tr("Your recording");
		c.diagram.preview = tr("Your screen");
		c.diagram.onlyYou = tr("Only you");
		c.diagram.cloud = tr("VocalStack");
		c.diagram.phone = tr("Phones and browsers");
		c.diagram.audio = tr("audio");
		c.diagram.link = tr("Live link");
		c.diagram.cc = tr("CC");
		c.diagram.description =
			tr("OBS Studio sends On video captions into your stream and your recording, and CC captions "
			   "into your stream only. My preview stays on your screen, for you only. VocalStack also "
			   "sends live captions to phones and browsers at your broadcast link.");

		c.onVideo.name = tr("On video");
		c.onVideo.headline = tr("Captions in the picture");
		c.onVideo.body = tr("Adds a \"VocalStack Captions\" source to your scene. Sample shows a caption for a "
				    "minute so you can drag it into place. Style it in the source's properties.");
		c.onVideo.whoSees = tr("Everyone. It's part of your video, so it shows in the stream and in recordings.");
		c.onVideo.bestFor = tr("Captions that should always show, recordings included.");

		c.cc.name = tr("CC button");
		c.cc.headline = tr("Captions viewers switch on");
		c.cc.body = tr("Sends closed captions inside your stream in one language, your Default CC: the "
			       "spoken one, or one you pick. Viewers turn them on with the CC button on YouTube "
			       "or Twitch.");
		c.cc.whoSees = tr("Viewers who turn on CC, during the live stream.");
		c.cc.bestFor = tr("Letting each viewer decide, without covering your video.");
		c.cc.note = tr("Live stream only. Recordings don't keep them. Languages in other alphabets, like "
			       "Japanese or Arabic, can't be sent. Some letters, like Danish æ, drop out. For those, "
			       "or for more than one language, the plugin offers a link with every language.");

		c.preview.name = tr("My preview");
		c.preview.headline = tr("Captions just for you");
		c.preview.body = tr("Draws captions over the OBS preview so you can check what VocalStack hears. A tag "
				    "on them reads \"PREVIEW ONLY · VIEWERS DON'T SEE THIS\".");
		c.preview.whoSees = tr("Only you. They never reach your stream or recordings.");
		c.preview.bestFor = tr("Keeping an eye on the transcription while you stream.");

		c.link.name = tr("Broadcast link");
		c.link.headline = tr("Captions on any device");
		c.link.body = tr("Your broadcast has its own link on live.vocalstack.com. Listeners open it on any "
				 "device and read along live in their own language. It works with any caption setting.");
		c.link.whoSees = tr("Anyone you share the link with.");
		c.link.bestFor = tr("In-person audiences and viewers who need another language.");

		c.labels.whoSees = tr("Who sees it");
		c.labels.bestFor = tr("Best for");
		c.tipLabel = tr("Which should I use?");
		c.tip = tr("You can turn on more than one. Use On video if captions should stay in your recordings. "
			   "Use the CC button if viewers should choose. Share the broadcast link when people need a "
			   "translation.");
		c.button.close = tr("Got it");
		c.button.closeX = tr("Close");
		return c;
	}
};

// "How broadcasts work": why a broadcast's link is the one to share.
struct BroadcastGuideCopy {
	Q_DECLARE_TR_FUNCTIONS(BroadcastGuide)

public:
	QString title, intro;
	CaptionsGuideCopy::Kind page, live, without;

	static BroadcastGuideCopy get()
	{
		BroadcastGuideCopy c;
		c.title = tr("How broadcasts work");
		c.intro = tr("A broadcast gives your captions one link that never changes.");
		c.page.name = tr("Share once");
		c.page.headline = tr("A page of your own");
		c.page.body = tr("A broadcast is a page at live.vocalstack.com/your-name. Share it once: in your bio, "
				 "your panels or your video description.");
		c.live.name = tr("Every stream");
		c.live.headline = tr("Live whenever you are");
		c.live.body = tr("Each time you start transcribing with the broadcast chosen, that same link shows your "
				 "live captions. Listeners choose their language there.");
		c.without.name = tr("Without a broadcast");
		c.without.headline = tr("A new link each stream");
		c.without.body = tr("Each stream gets its own link, so you share a new one every time. Choose or make a "
				    "broadcast under BROADCAST at the top of the dock.");
		return c;
	}
};

namespace {

// ---------------------------------------------------------------------------
// Colours: the four kinds of caption, and the drawing's materials.
// ---------------------------------------------------------------------------

QColor alpha(QColor c, int a)
{
	c.setAlpha(a);
	return c;
}

QColor mix(const QColor &a, const QColor &b, qreal t)
{
	return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
				float(a.blueF() + (b.blueF() - a.blueF()) * t), 1.0f);
}

struct Pal {
	bool dark = true;
	QColor fg, muted, panel, stage, brandRing;
	// The kinds: the brand blue and three accents; text on them.
	QColor onVideo, cc, preview, link, onAccent;
	// Devices, screens and the little scene on them.
	QColor deviceTop, deviceBottom, deviceEdge, screen, sky1, sky2, hillBack, hillFront, sun, person;

	static Pal of(const QWidget *w)
	{
		const Theme t = Theme::of(w);
		Pal c;
		c.dark = t.dark;
		const QColor win = w->palette().window().color();
		c.muted = QColor(t.muted);
		c.brandRing = QColor(t.brand);
		if (c.dark) {
			c.fg = QColor(255, 255, 255);
			c.panel = mix(win, Qt::white, 0.06);
			c.stage = mix(win, Qt::black, 0.18);
			c.onVideo = QColor(t.brand);
			c.cc = QColor("#a796fa");
			c.preview = QColor("#3fcfb2");
			c.link = QColor("#f38db8");
			c.onAccent = QColor("#13142b");
			c.deviceTop = QColor("#3a3f50");
			c.deviceBottom = QColor("#2b2f3c");
			c.deviceEdge = QColor(255, 255, 255, 34);
			c.screen = QColor("#10131b");
			c.sky1 = QColor("#1f3157");
			c.sky2 = QColor("#3d5a8f");
			c.hillBack = QColor("#2e4775");
			c.hillFront = QColor("#22375c");
			c.sun = QColor("#f4c86a");
			c.person = QColor("#131b2d");
		} else {
			c.fg = QColor("#1b1e27");
			c.panel = QColor("#ffffff");
			c.stage = mix(win, Qt::white, 0.45);
			c.onVideo = QColor(t.brand);
			c.cc = QColor("#6a4bd1");
			c.preview = QColor("#0c7d6b");
			c.link = QColor("#bd3a72");
			c.onAccent = QColor("#ffffff");
			c.deviceTop = QColor("#ffffff");
			c.deviceBottom = QColor("#e6e9f1");
			c.deviceEdge = QColor(0, 0, 0, 46);
			c.screen = QColor("#ffffff");
			c.sky1 = QColor("#a7c6ee");
			c.sky2 = QColor("#dce9f9");
			c.hillBack = QColor("#8db0de");
			c.hillFront = QColor("#6c95cb");
			c.sun = QColor("#f2b84b");
			c.person = QColor("#40598a");
		}
		return c;
	}
};

QString rgba(const QColor &c, int a)
{
	return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(a);
}

// ---------------------------------------------------------------------------
// Drawing helpers, in the diagram's 400-wide units.
// ---------------------------------------------------------------------------

QFont pxFont(int px, QFont::Weight weight = QFont::Normal)
{
	QFont f = QApplication::font();
	f.setPixelSize(px);
	f.setWeight(weight);
	return f;
}

void deviceBody(QPainter &p, const QRectF &r, qreal radius, const Pal &c)
{
	QLinearGradient g(r.topLeft(), r.bottomLeft());
	g.setColorAt(0, c.deviceTop);
	g.setColorAt(1, c.deviceBottom);
	p.setPen(QPen(c.deviceEdge, 1));
	p.setBrush(g);
	p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
}

// A little live scene: sky, sun, hills and, when `person`, someone talking.
void scene(QPainter &p, const QRectF &r, qreal radius, const Pal &c, bool person)
{
	p.save();
	QPainterPath clip;
	clip.addRoundedRect(r, radius, radius);
	p.setClipPath(clip);
	QLinearGradient sky(r.topLeft(), r.bottomLeft());
	sky.setColorAt(0, c.sky1);
	sky.setColorAt(1, c.sky2);
	p.fillRect(r, sky);
	const qreal x = r.left(), y = r.top(), w = r.width(), h = r.height();
	p.setPen(Qt::NoPen);
	p.setBrush(c.sun);
	p.drawEllipse(QPointF(x + w * 0.8, y + h * 0.27), h * 0.1, h * 0.1);
	QPainterPath back;
	back.moveTo(x, y + h * 0.66);
	back.cubicTo(x + w * 0.2, y + h * 0.44, x + w * 0.4, y + h * 0.48, x + w * 0.58, y + h * 0.62);
	back.cubicTo(x + w * 0.72, y + h * 0.52, x + w * 0.86, y + h * 0.46, x + w, y + h * 0.54);
	back.lineTo(x + w, y + h);
	back.lineTo(x, y + h);
	back.closeSubpath();
	p.setBrush(c.hillBack);
	p.drawPath(back);
	QPainterPath front;
	front.moveTo(x, y + h * 0.82);
	front.cubicTo(x + w * 0.3, y + h * 0.66, x + w * 0.62, y + h * 0.7, x + w, y + h * 0.78);
	front.lineTo(x + w, y + h);
	front.lineTo(x, y + h);
	front.closeSubpath();
	p.setBrush(c.hillFront);
	p.drawPath(front);
	if (person) {
		const qreal cx = x + w * 0.34, head = h * 0.13;
		p.setBrush(c.person);
		p.drawEllipse(QPointF(cx, y + h * 0.42), head, head);
		QPainterPath body;
		body.moveTo(cx - head * 2.3, y + h);
		body.cubicTo(cx - head * 2.3, y + h * 0.66, cx - head * 1.2, y + h * 0.6, cx, y + h * 0.6);
		body.cubicTo(cx + head * 1.2, y + h * 0.6, cx + head * 2.3, y + h * 0.66, cx + head * 2.3, y + h);
		body.closeSubpath();
		p.drawPath(body);
	}
	p.restore();
}

// A caption: a rounded bar with a line of "words" in it. Dashed: an outline
// (what only you see).
void captionBar(QPainter &p, const QRectF &bar, const QColor &fill, const QColor &ink, bool dashed = false)
{
	p.save();
	const qreal radius = qMin(3.0, bar.height() / 2);
	if (dashed) {
		QPen pen(fill, 1.2, Qt::CustomDashLine, Qt::RoundCap);
		pen.setDashPattern({2.4, 2.0});
		p.setPen(pen);
		p.setBrush(alpha(fill, 70));
	} else {
		p.setPen(Qt::NoPen);
		p.setBrush(fill);
	}
	p.drawRoundedRect(bar, radius, radius);
	if (bar.height() >= 7) {
		static const qreal words[] = {0.2, 0.12, 0.17, 0.09, 0.15};
		const qreal pad = bar.height() * 0.55, gap = 2.6, lineH = qMax(1.6, bar.height() * 0.26);
		const qreal room = bar.width() - pad * 2 - gap * 4;
		qreal sum = 0;
		for (qreal wd : words)
			sum += wd;
		qreal at = bar.left() + pad;
		p.setPen(Qt::NoPen);
		p.setBrush(dashed ? fill : ink);
		for (qreal wd : words) {
			const qreal len = room * wd / sum;
			p.drawRoundedRect(QRectF(at, bar.center().y() - lineH / 2, len, lineH), lineH / 2, lineH / 2);
			at += len + gap;
		}
	}
	p.restore();
}

void arrowHead(QPainter &p, const QPainterPath &path, const QColor &col, qreal size)
{
	const qreal a = qDegreesToRadians(path.angleAtPercent(1));
	const QPointF dir(std::cos(a), -std::sin(a)), perp(-dir.y(), dir.x());
	const QPointF tip = path.pointAtPercent(1) + dir * (size * 0.35);
	QPainterPath head;
	head.moveTo(tip);
	head.lineTo(tip - dir * size + perp * size * 0.6);
	head.quadTo(tip - dir * size * 0.7, tip - dir * size - perp * size * 0.6);
	head.closeSubpath();
	p.setPen(Qt::NoPen);
	p.setBrush(col);
	p.drawPath(head);
}

void arrow(QPainter &p, const QPainterPath &path, const QColor &col, qreal width, bool dashed = false)
{
	QPen pen(col, width, dashed ? Qt::CustomDashLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	if (dashed)
		pen.setDashPattern({2.0, 2.6});
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	p.drawPath(path);
	arrowHead(p, path, col, 4 + width * 2);
}

// A dot riding an arrow: which kind of caption it carries.
void payload(QPainter &p, const QPointF &at, const QColor &col, const Pal &c)
{
	p.setPen(QPen(c.stage, 2.2));
	p.setBrush(col);
	p.drawEllipse(at, 4.2, 4.2);
}

void label(QPainter &p, const QPointF &centreTop, const QString &text, const Pal &c, qreal maxW = 130)
{
	const QFont f = pxFont(11, QFont::DemiBold);
	p.setFont(f);
	p.setPen(alpha(c.fg, c.dark ? 215 : 220));
	const QString t = QFontMetricsF(f).elidedText(text, Qt::ElideRight, maxW);
	p.drawText(QRectF(centreTop.x() - maxW / 2, centreTop.y(), maxW, 15), Qt::AlignHCenter | Qt::AlignTop, t);
}

void eyeGlyph(QPainter &p, const QPointF &centre, qreal w, const QColor &col)
{
	QPainterPath eye;
	eye.moveTo(centre.x() - w / 2, centre.y());
	eye.quadTo(centre.x(), centre.y() - w * 0.62, centre.x() + w / 2, centre.y());
	eye.quadTo(centre.x(), centre.y() + w * 0.62, centre.x() - w / 2, centre.y());
	p.setPen(QPen(col, qMax(1.0, w * 0.12), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(Qt::NoBrush);
	p.drawPath(eye);
	p.setPen(Qt::NoPen);
	p.setBrush(col);
	p.drawEllipse(centre, w * 0.17, w * 0.17);
}

// ---------------------------------------------------------------------------
// The diagram: OBS and where its captions go.
// ---------------------------------------------------------------------------

class Diagram : public QWidget {
public:
	static constexpr qreal LW = 400, LH = 308;

	Diagram(const Pal &pal, const CaptionsGuideCopy &copy, QWidget *parent) : QWidget(parent), c(pal), t(copy)
	{
		QSizePolicy sp(QSizePolicy::Expanding, QSizePolicy::Preferred);
		sp.setHeightForWidth(true);
		setSizePolicy(sp);
		setAccessibleName(copy.title);
		setAccessibleDescription(copy.diagram.description);
		setToolTip(QString());
	}
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int w) const override { return qRound(w * LH / LW); }
	QSize sizeHint() const override { return QSize(int(LW), int(LH)); }
	QSize minimumSizeHint() const override { return QSize(300, heightForWidth(300)); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
		const qreal s = width() / LW;
		// The stage: a rounded well with a faint dot grid.
		const QRectF stage = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
		p.setPen(QPen(alpha(c.fg, c.dark ? 20 : 22), 1));
		p.setBrush(c.stage);
		p.drawRoundedRect(stage, 14, 14);
		p.scale(s, s);
		p.save();
		QPainterPath clip;
		clip.addRoundedRect(QRectF(1, 1, LW - 2, LH - 2), 13 / s, 13 / s);
		p.setClipPath(clip);
		p.setPen(Qt::NoPen);
		p.setBrush(alpha(c.fg, c.dark ? 16 : 22));
		for (qreal y = 10; y < LH; y += 14)
			for (qreal x = 10; x < LW; x += 14)
				p.drawEllipse(QPointF(x, y), 0.75, 0.75);
		p.restore();

		const QColor wire = alpha(c.fg, c.dark ? 120 : 130);

		// OBS: a monitor with a scene and an On video caption.
		const QRectF obs(16, 20, 136, 82);
		{
			const qreal cx = obs.center().x();
			deviceBody(p, QRectF(cx - 6, obs.bottom() - 1, 12, 9), 1, c);
			deviceBody(p, QRectF(cx - 25, obs.bottom() + 7, 50, 5), 2.5, c);
			deviceBody(p, obs, 8, c);
			const QRectF in = obs.adjusted(4, 4, -4, -4);
			scene(p, in, 4.5, c, true);
			captionBar(p, QRectF(in.left() + 12, in.bottom() - 17, in.width() - 24, 11), c.onVideo, c.onAccent);
			// A little live dot, top left.
			p.setPen(Qt::NoPen);
			p.setBrush(QColor(c.dark ? "#f78472" : "#d4412b"));
			p.drawEllipse(QPointF(in.left() + 7, in.top() + 7), 2.4, 2.4);
			label(p, QPointF(cx, obs.bottom() + 15), t.diagram.obs, c);
		}

		// Stream: a player with the On video caption and a CC button.
		const QRectF stream(254, 12, 130, 74);
		{
			deviceBody(p, stream, 8, c);
			const QRectF in = stream.adjusted(4, 4, -4, -4);
			scene(p, in, 4.5, c, false);
			p.save();
			QPainterPath playerClip;
			playerClip.addRoundedRect(in, 4.5, 4.5);
			p.setClipPath(playerClip);
			const QRectF bar(in.left(), in.bottom() - 14, in.width(), 14);
			p.fillRect(bar, QColor(0, 0, 0, c.dark ? 150 : 110));
			p.setPen(QPen(QColor(255, 255, 255, 80), 2, Qt::SolidLine, Qt::RoundCap));
			const qreal py = bar.center().y(), x0 = bar.left() + 7, x1 = bar.right() - 36;
			p.drawLine(QPointF(x0, py), QPointF(x1, py));
			p.setPen(QPen(QColor(255, 255, 255, 230), 2, Qt::SolidLine, Qt::RoundCap));
			p.drawLine(QPointF(x0, py), QPointF(x0 + (x1 - x0) * 0.62, py));
			p.restore();
			// The play button.
			const QPointF pc(in.center().x(), in.top() + (in.height() - 28) / 2 + 3);
			p.setPen(Qt::NoPen);
			p.setBrush(QColor(0, 0, 0, c.dark ? 120 : 90));
			p.drawEllipse(pc, 11, 11);
			QPainterPath tri;
			tri.moveTo(pc + QPointF(-3.2, -5));
			tri.lineTo(pc + QPointF(5.2, 0));
			tri.lineTo(pc + QPointF(-3.2, 5));
			tri.closeSubpath();
			p.setBrush(Qt::white);
			p.drawPath(tri);
			captionBar(p, QRectF(in.left() + 14, in.bottom() - 28, in.width() - 28, 10), c.onVideo, c.onAccent);
			// CC: a button in the player's bar, in the CC colour.
			{
				const QFont f = pxFont(8, QFont::Bold);
				const QRectF cc(in.right() - 29, in.bottom() - 12.5, 24, 11);
				p.setPen(Qt::NoPen);
				p.setBrush(c.cc);
				p.drawRoundedRect(cc, 3, 3);
				p.setFont(f);
				p.setPen(c.onAccent);
				p.drawText(cc, Qt::AlignCenter, t.diagram.cc);
			}
			label(p, QPointF(stream.center().x(), stream.bottom() + 6), t.diagram.stream, c);
		}

		// Recording: a film strip, the caption in every frame; no CC.
		const QRectF rec(254, 120, 130, 52);
		{
			p.setPen(QPen(c.deviceEdge, 1));
			p.setBrush(c.dark ? QColor("#22252f") : QColor("#3b4255"));
			p.drawRoundedRect(rec, 6, 6);
			p.setPen(Qt::NoPen);
			p.setBrush(c.dark ? alpha(c.stage, 255) : QColor("#e9ecf3"));
			for (qreal x = rec.left() + 6; x + 5 < rec.right() - 3; x += 9) {
				p.drawRoundedRect(QRectF(x, rec.top() + 3.2, 5, 3.6), 1, 1);
				p.drawRoundedRect(QRectF(x, rec.bottom() - 6.8, 5, 3.6), 1, 1);
			}
			const qreal pad = 6, gap = 4, fw = (rec.width() - pad * 2 - gap * 2) / 3;
			for (int i = 0; i < 3; i++) {
				const QRectF fr(rec.left() + pad + i * (fw + gap), rec.top() + 10.5, fw, rec.height() - 21);
				scene(p, fr, 2, c, i == 1);
				captionBar(p, QRectF(fr.left() + 4, fr.bottom() - 8, fr.width() - 8, 5), c.onVideo, c.onAccent);
			}
			// CC, struck through: recordings don't carry it.
			{
				const QFont f = pxFont(9, QFont::Bold);
				const QRectF cc(rec.right() - 24, rec.top() - 9, 32, 17);
				p.setPen(QPen(alpha(c.muted, 200), 1.2));
				p.setBrush(c.stage);
				p.drawRoundedRect(cc, 7.5, 7.5);
				p.setFont(f);
				p.setPen(c.muted);
				p.drawText(cc, Qt::AlignCenter, t.diagram.cc);
				p.setPen(QPen(c.muted, 1.2, Qt::SolidLine, Qt::RoundCap));
				p.drawLine(QPointF(cc.left() + 4, cc.bottom() - 2), QPointF(cc.right() - 4, cc.top() + 2));
			}
			label(p, QPointF(rec.center().x(), rec.bottom() + 6), t.diagram.recording, c);
		}

		// OBS → Stream (On video and CC) and → Recording (On video).
		{
			QPainterPath a1(QPointF(obs.right() + 8, obs.top() + 28));
			a1.cubicTo(QPointF(188, 38), QPointF(220, 42), QPointF(stream.left() - 9, stream.center().y()));
			arrow(p, a1, wire, 1.6);
			payload(p, a1.pointAtPercent(0.40), c.onVideo, c);
			payload(p, a1.pointAtPercent(0.58), c.cc, c);
			QPainterPath a2(QPointF(obs.right() + 8, obs.top() + 50));
			a2.cubicTo(QPointF(206, 70), QPointF(204, rec.center().y()), QPointF(rec.left() - 9, rec.center().y()));
			arrow(p, a2, wire, 1.6);
			payload(p, a2.pointAtPercent(0.5), c.onVideo, c);
		}

		// Your screen: a laptop showing the preview with a dashed caption.
		const QRectF lap(32, 166, 104, 62);
		{
			deviceBody(p, QRectF(lap.left() - 13, lap.bottom() - 0.5, lap.width() + 26, 6), 3, c);
			p.setPen(Qt::NoPen);
			p.setBrush(alpha(c.fg, c.dark ? 40 : 34));
			p.drawRoundedRect(QRectF(lap.center().x() - 9, lap.bottom() - 0.5, 18, 2.2), 1.1, 1.1);
			deviceBody(p, lap, 6, c);
			const QRectF in = lap.adjusted(3.5, 3.5, -3.5, -3.5);
			scene(p, in, 3, c, true);
			captionBar(p, QRectF(in.left() + 10, in.bottom() - 15, in.width() - 20, 10), c.preview, c.onAccent, true);
			// Only you.
			const QFont f = pxFont(9, QFont::Bold);
			const qreal h = 17, w = QFontMetricsF(f).horizontalAdvance(t.diagram.onlyYou) + 30;
			const QRectF r(lap.right() + 12 - w, lap.top() - 9, w, h);
			p.setPen(QPen(c.stage, 2));
			p.setBrush(c.preview);
			p.drawRoundedRect(r, h / 2, h / 2);
			eyeGlyph(p, QPointF(r.left() + 11, r.center().y()), 10, c.onAccent);
			p.setFont(f);
			p.setPen(c.onAccent);
			p.drawText(r.adjusted(19, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, t.diagram.onlyYou);
			label(p, QPointF(lap.center().x(), lap.bottom() + 11), t.diagram.preview, c);
		}

		// OBS's audio goes up to VocalStack.
		const QPointF cloudC(216, 226);
		{
			QPainterPath a(QPointF(obs.right() - 6, obs.bottom() + 6));
			a.cubicTo(QPointF(170, 140), QPointF(208, 160), QPointF(cloudC.x() - 2, cloudC.y() - 30));
			arrow(p, a, alpha(c.muted, 200), 1.3, true);
			const QFont f = pxFont(9, QFont::Medium);
			const QPointF at = a.pointAtPercent(0.52);
			const qreal w = QFontMetricsF(f).horizontalAdvance(t.diagram.audio) + 10;
			const QRectF r(at.x() - w / 2 + 2, at.y() - 7, w, 14);
			p.setPen(Qt::NoPen);
			p.setBrush(c.stage);
			p.drawRoundedRect(r, 7, 7);
			p.setFont(f);
			p.setPen(c.muted);
			p.drawText(r, Qt::AlignCenter, t.diagram.audio);
		}

		// VocalStack: a cloud with a voice in it.
		{
			QPainterPath cloud, puff1, puff2, puff3;
			cloud.addRoundedRect(QRectF(cloudC.x() - 34, cloudC.y() - 6, 68, 24), 12, 12);
			puff1.addEllipse(QPointF(cloudC.x() - 14, cloudC.y() - 5), 14, 14);
			puff2.addEllipse(QPointF(cloudC.x() + 8, cloudC.y() - 11), 17, 17);
			puff3.addEllipse(QPointF(cloudC.x() + 24, cloudC.y() + 2), 11, 11);
			cloud = cloud.united(puff1).united(puff2).united(puff3);
			QLinearGradient g(cloudC + QPointF(0, -28), cloudC + QPointF(0, 18));
			g.setColorAt(0, c.deviceTop);
			g.setColorAt(1, c.deviceBottom);
			p.setPen(QPen(alpha(c.onVideo, c.dark ? 150 : 130), 1.2));
			p.setBrush(g);
			p.drawPath(cloud);
			static const qreal bars[] = {5, 10, 16, 11, 14, 7, 4};
			QLinearGradient bg(cloudC + QPointF(-18, 0), cloudC + QPointF(18, 0));
			bg.setColorAt(0, c.onVideo);
			bg.setColorAt(1, c.link);
			p.setPen(Qt::NoPen);
			p.setBrush(bg);
			qreal x = cloudC.x() - (7 * 3.2 + 6 * 2.3) / 2;
			for (qreal h : bars) {
				p.drawRoundedRect(QRectF(x, cloudC.y() + 2 - h / 2, 3.2, h), 1.6, 1.6);
				x += 3.2 + 2.3;
			}
			label(p, QPointF(cloudC.x(), cloudC.y() + 24), t.diagram.cloud, c);
		}

		// The broadcast link: a phone with live captions and a translation.
		const QRectF phone(314, 202, 44, 78);
		{
			QPainterPath a(QPointF(cloudC.x() + 40, cloudC.y() - 2));
			a.cubicTo(QPointF(276, 218), QPointF(290, 230), QPointF(phone.left() - 8, phone.top() + 40));
			arrow(p, a, c.link, 1.8);
			p.setFont(pxFont(9, QFont::DemiBold));
			p.setPen(c.link);
			p.drawText(QRectF(276 - 40, cloudC.y() + 18, 80, 12), Qt::AlignCenter,
				   t.diagram.link);
			deviceBody(p, phone, 9, c);
			const QRectF in = phone.adjusted(3, 3, -3, -3);
			p.setPen(Qt::NoPen);
			p.setBrush(c.screen);
			p.drawRoundedRect(in, 6.5, 6.5);
			p.setBrush(alpha(c.fg, c.dark ? 60 : 50));
			p.drawRoundedRect(QRectF(in.center().x() - 7, in.top() + 3.5, 14, 3.4), 1.7, 1.7);
			p.setBrush(c.link);
			p.drawEllipse(QPointF(in.left() + 6.5, in.top() + 13), 2, 2);
			p.setBrush(alpha(c.fg, c.dark ? 70 : 60));
			p.drawRoundedRect(QRectF(in.left() + 11, in.top() + 12, 16, 2.2), 1.1, 1.1);
			const qreal lw = in.width() - 10;
			static const qreal said[] = {0.95, 0.72, 0.86};
			static const qreal trans[] = {0.8, 0.58};
			qreal y = in.top() + 22;
			p.setBrush(c.link);
			for (qreal f : said) {
				p.drawRoundedRect(QRectF(in.left() + 5, y, lw * f, 3.2), 1.6, 1.6);
				y += 6;
			}
			y += 3;
			p.setBrush(alpha(c.link, 120));
			for (qreal f : trans) {
				p.drawRoundedRect(QRectF(in.left() + 5, y, lw * f, 3.2), 1.6, 1.6);
				y += 6;
			}
			// A language pill at the bottom.
			p.setPen(QPen(alpha(c.link, 170), 1));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(QRectF(in.left() + 5, in.bottom() - 11, 17, 7), 3.5, 3.5);
			label(p, QPointF(phone.center().x() - 8, phone.bottom() + 6), t.diagram.phone, c, 124);
		}
	}

private:
	Pal c;
	CaptionsGuideCopy t;
};

// ---------------------------------------------------------------------------
// The cards' badges and the ✕.
// ---------------------------------------------------------------------------

enum class Glyph { Monitor, Cc, Eye, Phone, Link, Fresh };

class Badge : public QWidget {
public:
	Badge(Glyph g, const QColor &col, bool isDark, QWidget *parent) : QWidget(parent), glyph(g), colour(col), dark(isDark)
	{
		setFixedSize(30, 30);
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(QPen(alpha(colour, dark ? 70 : 60), 1));
		p.setBrush(alpha(colour, dark ? 40 : 26));
		p.drawRoundedRect(QRectF(0.5, 0.5, 29, 29), 9, 9);
		const QPen pen(colour, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
		p.setPen(pen);
		p.setBrush(Qt::NoBrush);
		switch (glyph) {
		case Glyph::Monitor:
			p.drawRoundedRect(QRectF(7.5, 8.5, 15, 11), 2, 2);
			p.drawLine(QPointF(15, 19.5), QPointF(15, 21.5));
			p.drawLine(QPointF(12, 22), QPointF(18, 22));
			p.setPen(Qt::NoPen);
			p.setBrush(colour);
			p.drawRoundedRect(QRectF(10, 15, 10, 2.6), 1.3, 1.3);
			break;
		case Glyph::Cc: {
			p.drawRoundedRect(QRectF(6.5, 9.5, 17, 12), 3, 3);
			QFont f = pxFont(8, QFont::Black);
			p.setFont(f);
			p.setPen(colour);
			p.drawText(QRectF(6.5, 9.5, 17, 12), Qt::AlignCenter, QStringLiteral("CC"));
			break;
		}
		case Glyph::Eye:
			eyeGlyph(p, QPointF(15, 15), 17, colour);
			break;
		case Glyph::Link: {
			// Two links of a chain, on a slant.
			p.save();
			p.translate(15, 15);
			p.rotate(-45);
			p.drawRoundedRect(QRectF(-9.5, -3.5, 10.5, 7), 3.5, 3.5);
			p.drawRoundedRect(QRectF(-1, -3.5, 10.5, 7), 3.5, 3.5);
			p.restore();
			break;
		}
		case Glyph::Fresh: {
			// A circling arrow: made again.
			p.drawArc(QRectF(8.5, 8.5, 13, 13), 60 * 16, 290 * 16);
			const QPointF tip(15 + 6.5 * std::cos(qDegreesToRadians(60.0)),
					  15 - 6.5 * std::sin(qDegreesToRadians(60.0)));
			p.drawLine(tip, tip + QPointF(-3.6, -1.2));
			p.drawLine(tip, tip + QPointF(0.4, 3.6));
			break;
		}
		case Glyph::Phone:
			p.drawRoundedRect(QRectF(10.5, 6.5, 10, 17), 2.5, 2.5);
			p.drawLine(QPointF(13, 12.5), QPointF(18, 12.5));
			p.drawLine(QPointF(13, 15.5), QPointF(16.5, 15.5));
			p.setPen(Qt::NoPen);
			p.setBrush(colour);
			p.drawEllipse(QPointF(15.5, 20.5), 0.9, 0.9);
			break;
		}
	}

private:
	Glyph glyph;
	QColor colour;
	bool dark;
};

class CloseX : public QAbstractButton {
public:
	CloseX(const Pal &pal, QWidget *parent) : QAbstractButton(parent), c(pal)
	{
		setFixedSize(30, 30);
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::TabFocus);
		setAttribute(Qt::WA_Hover);
	}

protected:
	bool event(QEvent *e) override
	{
		if (e->type() == QEvent::HoverEnter || e->type() == QEvent::HoverLeave)
			update();
		return QAbstractButton::event(e);
	}
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
		const bool hot = underMouse() || isDown();
		if (hasFocus()) {
			p.setPen(QPen(c.brandRing, 2));
			p.setBrush(alpha(c.fg, 16));
			p.drawEllipse(r);
		} else if (hot) {
			p.setPen(Qt::NoPen);
			p.setBrush(alpha(c.fg, isDown() ? 36 : 22));
			p.drawEllipse(r);
		}
		p.setPen(QPen(alpha(c.fg, hot || hasFocus() ? 230 : 160), 1.6, Qt::SolidLine, Qt::RoundCap));
		const QPointF m = r.center();
		const qreal d = 4.5;
		p.drawLine(m + QPointF(-d, -d), m + QPointF(d, d));
		p.drawLine(m + QPointF(d, -d), m + QPointF(-d, d));
	}

private:
	Pal c;
};

// ---------------------------------------------------------------------------
// The modal: a dimmed backdrop over the OBS window, a rounded panel centred
// on it; the title stays at the top, Got it at the bottom, and what is
// between scrolls when the window is short.
// ---------------------------------------------------------------------------

class Guide : public QDialog {
public:
	Guide(QWidget *from, QWidget *over, bool broadcasts = false);

protected:
	void paintEvent(QPaintEvent *) override;
	void mousePressEvent(QMouseEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void showEvent(QShowEvent *e) override;
	bool eventFilter(QObject *o, QEvent *e) override;

private:
	QWidget *card(const CaptionsGuideCopy::Kind &k, Glyph g, const QColor &col);
	void place();

	Pal c;
	QPointer<QWidget> over;
	QWidget *panel = nullptr, *body = nullptr, *header = nullptr, *footer = nullptr;
	QScrollArea *scroll = nullptr;
	QPushButton *gotIt = nullptr;
	QString metaStyle;
	// The captions guide side by side (the diagram left, the cards in a
	// grid right) when the window is wide enough; else one column.
	bool wide = false;
	// The page's text size (OBS's theme sets it), in points.
	qreal basePt = 13;
	QString size(qreal k) const { return QStringLiteral("font-size: %1pt;").arg(basePt * k, 0, 'f', 1); }
};

constexpr int PANEL_W = 440, WIDE_W = 980, PAD = 20, RADIUS = 18;

QWidget *Guide::card(const CaptionsGuideCopy::Kind &k, Glyph g, const QColor &col)
{
	const CaptionsGuideCopy t = CaptionsGuideCopy::get();
	auto *f = new QFrame;
	f->setProperty("role", "guideCard");
	auto *h = new QHBoxLayout(f);
	h->setContentsMargins(12, 12, 14, 13);
	h->setSpacing(12);
	h->addWidget(new Badge(g, col, c.dark, f), 0, Qt::AlignTop);
	auto *v = new QVBoxLayout;
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(0);
	h->addLayout(v, 1);

	auto *name = new QLabel(k.name);
	QFont nf = name->font();
	nf.setCapitalization(QFont::AllUppercase);
	nf.setLetterSpacing(QFont::AbsoluteSpacing, 0.8);
	nf.setWeight(QFont::DemiBold);
	name->setFont(nf);
	name->setStyleSheet(QStringLiteral("color: %1; %2").arg(col.name(), size(0.8)));
	v->addWidget(name);
	v->addSpacing(1);
	auto *head = new QLabel(k.headline);
	QFont hf = head->font();
	hf.setWeight(QFont::DemiBold);
	head->setFont(hf);
	head->setWordWrap(true);
	v->addWidget(head);
	v->addSpacing(4);
	auto *text = new QLabel(k.body);
	text->setTextFormat(Qt::PlainText);
	text->setWordWrap(true);
	text->setStyleSheet(QStringLiteral("color: %1;").arg(rgba(c.fg, c.dark ? 205 : 215)));
	v->addWidget(text);
	if (!k.whoSees.isEmpty() || !k.bestFor.isEmpty())
		v->addSpacing(8);
	auto meta = [&](const QString &what, const QString &value) {
		auto *l = new QLabel(metaStyle.arg(what.toHtmlEscaped(), value.toHtmlEscaped()));
		l->setTextFormat(Qt::RichText);
		l->setWordWrap(true);
		l->setStyleSheet(QStringLiteral("color: %1; %2").arg(c.muted.name(), size(0.92)));
		v->addWidget(l);
	};
	if (!k.whoSees.isEmpty()) {
		meta(t.labels.whoSees, k.whoSees);
		v->addSpacing(2);
	}
	if (!k.bestFor.isEmpty())
		meta(t.labels.bestFor, k.bestFor);
	if (!k.note.isEmpty()) {
		v->addSpacing(8);
		auto *note = new QLabel(k.note);
		note->setWordWrap(true);
		note->setStyleSheet(QStringLiteral("color: %1; %2").arg(c.muted.name(), size(0.85)));
		v->addWidget(note);
	}
	v->addStretch(1); // at the top when a grid row makes the card taller
	f->setAccessibleName(k.name);
	return f;
}

Guide::Guide(QWidget *from, QWidget *overWidget, bool broadcasts)
	: QDialog(overWidget, Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
	  c(Pal::of(from)),
	  over(overWidget)
{
	const CaptionsGuideCopy t = CaptionsGuideCopy::get();
	const BroadcastGuideCopy b = BroadcastGuideCopy::get();
	const QString title = broadcasts ? b.title : t.title, intro = broadcasts ? b.intro : t.intro;
	setObjectName("vsGuide");
	setAttribute(Qt::WA_TranslucentBackground);
	setAttribute(Qt::WA_DeleteOnClose);
	setModal(true);
	setWindowTitle(title);
	setAccessibleName(title);
	setAccessibleDescription(intro);
	setPalette(from->palette());
	metaStyle = QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>&nbsp;&nbsp;%3")
			    .arg(rgba(c.fg, c.dark ? 175 : 185), QStringLiteral("%1"), QStringLiteral("%2"));

	const Theme theme = Theme::of(from);
	setStyleSheet(theme.stylesheet() + QStringLiteral(R"(
#vsGuide { background: transparent; }
#vsGuidePanel, #vsGuideBody { background: transparent; }
#vsGuideScroll { background: transparent; border: none; }
#vsGuideScroll > QWidget > QWidget { background: transparent; }
#vsGuide QLabel { background: transparent; border: none; }
QFrame[role="guideCard"] { background: %1; border: 1px solid %2; border-radius: 12px; }
QFrame[role="guideCard"] QLabel { border: none; }
#vsGuideScroll QScrollBar:vertical { background: transparent; width: 8px; margin: 2px 0; border: none; }
#vsGuideScroll QScrollBar::handle:vertical { background: %3; border-radius: 4px; min-height: 28px; }
#vsGuideScroll QScrollBar::handle:vertical:hover { background: %4; }
#vsGuideScroll QScrollBar::add-line, #vsGuideScroll QScrollBar::sub-line { height: 0; border: none; background: none; }
#vsGuideScroll QScrollBar::add-page, #vsGuideScroll QScrollBar::sub-page { background: none; }
)")
				   .arg(rgba(c.fg, c.dark ? 9 : 6), rgba(c.fg, c.dark ? 22 : 20), rgba(c.fg, 50),
					rgba(c.fg, 90)));

	wide = !broadcasts && over && over->window()->width() >= WIDE_W + 32;
	panel = new QWidget(this);
	panel->setObjectName("vsGuidePanel");
	{
		// The size OBS's theme gives a label here: the cards' and the
		// title's sizes are set from it, as the theme's beats setFont().
		auto *probe = new QLabel(panel);
		probe->ensurePolished();
		basePt = probe->font().pointSizeF() > 0 ? probe->font().pointSizeF() : 13;
		delete probe;
	}
	auto *pv = new QVBoxLayout(panel);
	pv->setContentsMargins(0, 0, 0, 0);
	pv->setSpacing(0);

	// Title and ✕.
	header = new QWidget;
	auto *hh = new QHBoxLayout(header);
	hh->setContentsMargins(PAD, PAD - 2, PAD - 8, 10);
	hh->setSpacing(8);
	auto *heading = new QLabel(title);
	QFont tf = heading->font();
	tf.setWeight(QFont::DemiBold);
	heading->setFont(tf);
	heading->setStyleSheet(size(1.32));
	heading->setWordWrap(true);
	heading->setAccessibleName(title);
	hh->addWidget(heading, 1, Qt::AlignVCenter);
	auto *x = new CloseX(c, header);
	x->setAccessibleName(t.button.closeX);
	x->setToolTip(t.button.closeX);
	connect(x, &QAbstractButton::clicked, this, &QDialog::reject);
	hh->addWidget(x, 0, Qt::AlignTop);
	pv->addWidget(header);

	// What scrolls: the intro, the diagram, the cards, the tip.
	body = new QWidget;
	body->setObjectName("vsGuideBody");
	auto *bv = new QVBoxLayout(body);
	bv->setContentsMargins(PAD, 0, PAD, 4);
	bv->setSpacing(0);
	auto *introLabel = new QLabel(intro);
	introLabel->setWordWrap(true);
	introLabel->setStyleSheet(QStringLiteral("color: %1;").arg(c.muted.name()));
	bv->addWidget(introLabel);
	bv->addSpacing(GAP_FIELD);
	if (broadcasts) {
		bv->addWidget(card(b.page, Glyph::Link, c.link));
		bv->addSpacing(8);
		bv->addWidget(card(b.live, Glyph::Phone, c.link));
		bv->addSpacing(8);
		bv->addWidget(card(b.without, Glyph::Fresh, c.muted));
	} else if (wide) {
		// The picture on the left, the four cards in a 2 × 2 grid right.
		auto *row = new QHBoxLayout;
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(GAP_FIELD);
		auto *left = new QVBoxLayout;
		left->setContentsMargins(0, 0, 0, 0);
		auto *diagram = new Diagram(c, t, body);
		diagram->setFixedSize(int(Diagram::LW), int(Diagram::LH));
		left->addWidget(diagram);
		row->addLayout(left);
		auto *grid = new QGridLayout;
		grid->setContentsMargins(0, 0, 0, 0);
		grid->setSpacing(8);
		grid->addWidget(card(t.onVideo, Glyph::Monitor, c.onVideo), 0, 0);
		grid->addWidget(card(t.cc, Glyph::Cc, c.cc), 0, 1);
		grid->addWidget(card(t.preview, Glyph::Eye, c.preview), 1, 0);
		grid->addWidget(card(t.link, Glyph::Phone, c.link), 1, 1);
		grid->setColumnStretch(0, 1);
		grid->setColumnStretch(1, 1);
		row->addLayout(grid, 1);
		bv->addLayout(row);
		// The tip under the picture, where the column has room.
		if (!t.tip.isEmpty()) {
			left->addSpacing(GAP_FIELD);
			auto *tip = new QLabel(QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span><br>%3")
						       .arg(rgba(c.fg, c.dark ? 190 : 200), t.tipLabel.toHtmlEscaped(),
							    t.tip.toHtmlEscaped()));
			tip->setTextFormat(Qt::RichText);
			tip->setWordWrap(true);
			tip->setStyleSheet(QStringLiteral("color: %1; %2").arg(c.muted.name(), size(0.92)));
			tip->setFixedWidth(int(Diagram::LW));
			left->addWidget(tip);
		}
		left->addStretch(1);
	} else {
		bv->addWidget(new Diagram(c, t, body));
		bv->addSpacing(GAP_FIELD);
		bv->addWidget(card(t.onVideo, Glyph::Monitor, c.onVideo));
		bv->addSpacing(8);
		bv->addWidget(card(t.cc, Glyph::Cc, c.cc));
		bv->addSpacing(8);
		bv->addWidget(card(t.preview, Glyph::Eye, c.preview));
		bv->addSpacing(8);
		bv->addWidget(card(t.link, Glyph::Phone, c.link));
		if (!t.tip.isEmpty()) {
			bv->addSpacing(GAP_FIELD - 2);
			auto *tip = new QLabel(QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span><br>%3")
						       .arg(rgba(c.fg, c.dark ? 190 : 200), t.tipLabel.toHtmlEscaped(),
							    t.tip.toHtmlEscaped()));
			tip->setTextFormat(Qt::RichText);
			tip->setWordWrap(true);
			tip->setStyleSheet(QStringLiteral("color: %1; %2").arg(c.muted.name(), size(0.92)));
			bv->addWidget(tip);
		}
	}
	scroll = new QScrollArea;
	scroll->setObjectName("vsGuideScroll");
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidgetResizable(true);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setFocusPolicy(Qt::NoFocus);
	scroll->viewport()->setAutoFillBackground(false);
	scroll->setWidget(body);
	body->setAutoFillBackground(false);
	pv->addWidget(scroll, 1);

	// Got it.
	footer = new QWidget;
	auto *fh = new QHBoxLayout(footer);
	fh->setContentsMargins(PAD, 14, PAD, PAD);
	fh->addStretch(1);
	gotIt = new QPushButton(t.button.close);
	gotIt->setProperty("role", "primary");
	gotIt->setMinimumWidth(120);
	gotIt->setCursor(Qt::PointingHandCursor);
	gotIt->setDefault(true);
	gotIt->setAutoDefault(true);
	gotIt->setFocusPolicy(Qt::StrongFocus);
	connect(gotIt, &QPushButton::clicked, this, &QDialog::accept);
	fh->addWidget(gotIt);
	pv->addWidget(footer);

	setTabOrder(x, gotIt);
	setTabOrder(gotIt, x);

	if (over)
		over->installEventFilter(this);
	place();
	gotIt->setFocus(Qt::OtherFocusReason);
}

void Guide::place()
{
	QWidget *host = over ? over->window() : nullptr;
	if (host)
		setGeometry(host->geometry());
	const int w = qMin(wide ? WIDE_W : PANEL_W, width() - 32);
	const int want = header->sizeHint().height() + body->heightForWidth(w) + footer->sizeHint().height();
	const int room = height() - 48;
	int h = qMin(want, room);
	panel->setGeometry((width() - w) / 2, (height() - h) / 2, w, h);
	// Wrapped labels can need a little more than heightForWidth() said: grow
	// by what still scrolls, while the window has room.
	for (int i = 0; i < 3 && h < room; i++) {
		panel->layout()->activate();
		QCoreApplication::sendPostedEvents(body, QEvent::LayoutRequest);
		const int more = scroll->verticalScrollBar()->maximum();
		if (more <= 0)
			break;
		h = qMin(h + more, room);
		panel->setGeometry((width() - w) / 2, (height() - h) / 2, w, h);
	}
	update();
}

void Guide::showEvent(QShowEvent *e)
{
	QDialog::showEvent(e);
	// Polished now: the theme's sizes are in, so the panel fits its words.
	place();
	gotIt->setFocus(Qt::OtherFocusReason);
}

void Guide::resizeEvent(QResizeEvent *e)
{
	QDialog::resizeEvent(e);
	if (panel)
		place();
}

bool Guide::eventFilter(QObject *o, QEvent *e)
{
	if (o == over && (e->type() == QEvent::Move || e->type() == QEvent::Resize))
		place();
	return QDialog::eventFilter(o, e);
}

void Guide::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	p.fillRect(rect(), QColor(0, 0, 0, c.dark ? 130 : 90));
	const QRectF r = QRectF(panel->geometry());
	// A soft shadow, then the panel.
	p.setPen(Qt::NoPen);
	for (int i = 14; i > 0; i--) {
		p.setBrush(QColor(0, 0, 0, c.dark ? 7 : 4));
		p.drawRoundedRect(r.adjusted(-i, -i + 10, i, i + 10), RADIUS + i, RADIUS + i);
	}
	p.setPen(QPen(alpha(c.fg, c.dark ? 30 : 24), 1));
	p.setBrush(c.panel);
	p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), RADIUS, RADIUS);
	// When the middle scrolls, hairlines under the title and over Got it.
	if (scroll->verticalScrollBar()->maximum() > 0) {
		p.setPen(QPen(alpha(c.fg, c.dark ? 22 : 20), 1));
		const qreal top = r.top() + header->geometry().bottom() + 1, bottom = r.top() + footer->geometry().top();
		p.drawLine(QPointF(r.left() + 1, top + 0.5), QPointF(r.right() - 1, top + 0.5));
		p.drawLine(QPointF(r.left() + 1, bottom - 0.5), QPointF(r.right() - 1, bottom - 0.5));
	}
}

void Guide::mousePressEvent(QMouseEvent *e)
{
	if (!panel->geometry().contains(e->position().toPoint()))
		reject();
	else
		QDialog::mousePressEvent(e);
}

} // namespace

QDialog *showCaptionsGuide(QWidget *from, QWidget *over)
{
	auto *g = new Guide(from, over ? over : from->window());
	g->show();
	g->raise();
	g->activateWindow();
	return g;
}

QDialog *showBroadcastGuide(QWidget *from, QWidget *over)
{
	auto *g = new Guide(from, over ? over : from->window(), true);
	g->show();
	g->raise();
	g->activateWindow();
	return g;
}

} // namespace ui
