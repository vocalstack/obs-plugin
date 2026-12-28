#include "captions-guide.hpp"
#include "mirror.hpp"
#include "spoken-choice.hpp"
#include "translator.hpp"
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
		// The comparison: in the live stream, in recordings, the viewer
		// chooses the language.
		bool stream = false, recording = false, chooses = false;
	};
	QString title, intro;
	struct {
		QString obs, stream, recording, cloud, phone, audio, link, cc;
		// What a screen reader says for the picture.
		QString description;
	} diagram;
	Kind onVideo, cc, link;
	struct {
		QString whoSees, bestFor;
	} labels;
	QString tip, tipLabel;
	struct {
		QString stream, recording, chooses, yes, no;
	} columns;
	struct {
		QString close, closeX;
	} button;

	static CaptionsGuideCopy get()
	{
		CaptionsGuideCopy c;
		c.title = tr("How captions work");
		c.intro = tr("Turn on any mix. Each one reaches different people.");

		c.diagram.obs = tr("Your OBS");
		c.diagram.stream = tr("Live stream");
		c.diagram.recording = tr("Recording");
		c.diagram.cloud = tr("VocalStack");
		c.diagram.phone = tr("Phones and browsers");
		c.diagram.audio = tr("audio");
		c.diagram.link = tr("Viewer link");
		c.diagram.cc = tr("CC");
		c.diagram.description =
			tr("On video goes into your live stream and recording. Closed captions go into the live "
			   "stream only. VocalStack sends captions and translations to phones and browsers through "
			   "your viewer link.");

		c.columns.stream = tr("Live stream");
		c.columns.recording = tr("Recording");
		c.columns.chooses = tr("Viewer chooses");
		c.columns.yes = tr("Yes");
		c.columns.no = tr("No");

		c.onVideo.name = tr("On video");
		c.onVideo.body = tr("Captions drawn into your picture. Everyone sees them, recordings included.");
		c.onVideo.stream = c.onVideo.recording = true;

		c.cc.name = tr("Closed captions (CC)");
		c.cc.body = tr("Viewers turn them on with the CC button of the YouTube or Twitch player. One language.");
		c.cc.note = tr("Closed captions can't show some languages. Use On video or the viewer link for those.");
		c.cc.stream = c.cc.chooses = true;

		c.link.name = tr("Viewer link");
		c.link.body = tr("A page viewers open from a link or QR code, on any phone or browser. They pick one "
				 "of up to 10 languages, then read along or listen in your own voice.");
		c.link.note = tr("A broadcast's link never changes.");
		c.link.chooses = true;

		c.labels.whoSees = tr("Who sees it");
		c.labels.bestFor = tr("Best for");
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
		c.live.body = tr("Each time you start captions with the broadcast chosen, that same link shows your "
				 "live captions. Viewers choose their language there.");
		c.without.name = tr("Without a broadcast");
		c.without.headline = tr("A new link each stream");
		c.without.body = tr("Each stream gets its own link, so you share a new one every time. Choose or make a "
				    "broadcast under BROADCAST at the top of the dock.");
		return c;
	}
};

// "Which language will people speak?" and "See who said what".
struct SettingGuideCopy {
	Q_DECLARE_TR_FUNCTIONS(SettingGuide)

public:
	struct Choice {
		QString name, body;
		// One thing it is good for, one to watch for; both may be empty.
		QString good, mind;
	};
	QString title, intro, foot;
	QList<Choice> choices;
	// The other choice, and the one there is.
	QString other, keep;

	static SettingGuideCopy spoken(bool automatic, bool broadcast)
	{
		SettingGuideCopy c;
		c.title = tr("Which language will people speak?");
		c.choices = {
			{tr("One language"), tr("Everyone speaks the same language."), tr("The right language from the first line."),
			 tr("Other languages may come out wrong.")},
			{tr("Auto detect"), tr("People speak different languages."), tr("Follows people from language to language."),
			 tr("Needs a moment at the start. The first lines may be corrected.")},
		};
		c.foot = broadcast ? tr("Viewers pick the language they read.") : tr("For captions in another language, use Translate.");
		c.other = automatic ? tr("Use One language") : tr("Use Auto detect");
		c.keep = automatic ? tr("Keep Auto detect") : tr("Keep One language");
		return c;
	}
	static SettingGuideCopy speakers()
	{
		SettingGuideCopy c;
		c.title = tr("See who said what");
		c.intro = tr("VocalStack tells people apart by their voice and shows who is speaking. You can name them on the transcript.");
		c.choices = {
			{tr("When needed"), tr("Labels appear when more than one person speaks."), QString(), QString()},
			{tr("Always"), tr("Every line has a label, even with one speaker."), QString(), QString()},
			{tr("Off"), tr("Plain text, with no labels."), QString(), QString()},
		};
		return c;
	}
};

namespace {

// ---------------------------------------------------------------------------
// Colours: the three kinds of caption, and the drawing's materials.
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
	// The kinds: the brand blue and two accents; text on them.
	QColor onVideo, cc, link, onAccent;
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

// A caption: a rounded bar with a line of "words" in it.
void captionBar(QPainter &p, const QRectF &bar, const QColor &fill, const QColor &ink)
{
	p.save();
	const qreal radius = qMin(3.0, bar.height() / 2);
	p.setPen(Qt::NoPen);
	p.setBrush(fill);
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
		p.setBrush(ink);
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
	p.drawEllipse(at, 5.2, 5.2);
}

void label(QPainter &p, const QPointF &centreTop, const QString &text, const Pal &c, qreal maxW = 130)
{
	const QFont f = pxFont(11, QFont::DemiBold);
	p.setFont(f);
	p.setPen(alpha(c.fg, c.dark ? 215 : 220));
	const QString t = QFontMetricsF(f).elidedText(text, Qt::ElideRight, maxW);
	p.drawText(QRectF(centreTop.x() - maxW / 2, centreTop.y(), maxW, 15), Qt::AlignHCenter | Qt::AlignTop, t);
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
			label(p, QPointF(cx, obs.bottom() + 15), t.diagram.obs, c);
		}

		// Stream: a player with the On video caption and a CC button.
		const QRectF stream(254, 12, 130, 74);
		{
			deviceBody(p, stream, 8, c);
			const QRectF in = stream.adjusted(4, 4, -4, -4);
			scene(p, in, 4.5, c, false);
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


		// OBS's audio goes down to VocalStack.
		const QPointF cloudC(120, 236);
		{
			QPainterPath a(QPointF(obs.center().x(), obs.bottom() + 34));
			a.cubicTo(QPointF(obs.center().x(), 180), QPointF(cloudC.x() - 10, 180),
				  QPointF(cloudC.x() - 6, cloudC.y() - 30));
			arrow(p, a, alpha(c.muted, 200), 1.3, true);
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
			a.cubicTo(QPointF(200, 226), QPointF(260, 238), QPointF(phone.left() - 8, phone.top() + 40));
			arrow(p, a, c.link, 2.2);
			{
				const QFont f = pxFont(10, QFont::Bold);
				const QPointF at = a.pointAtPercent(0.5);
				const qreal w = QFontMetricsF(f).horizontalAdvance(t.diagram.link) + 12;
				const QRectF r(at.x() - w / 2, at.y() - 8, w, 16);
				p.setPen(Qt::NoPen);
				p.setBrush(c.stage);
				p.drawRoundedRect(r, 8, 8);
				p.setFont(f);
				p.setPen(c.link);
				p.drawText(r, Qt::AlignCenter, t.diagram.link);
			}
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
			qreal y = in.top() + 22;
			p.setBrush(c.link);
			for (qreal f : said) {
				p.drawRoundedRect(QRectF(in.left() + 5, y, lw * f, 3.2), 1.6, 1.6);
				y += 6;
			}
			// Listening: a speaker and its sound.
			{
				const QPointF sp(in.left() + 9, y + 7);
				p.setBrush(c.link);
				QPainterPath body;
				body.moveTo(sp + QPointF(-4, -2));
				body.lineTo(sp + QPointF(-1.5, -2));
				body.lineTo(sp + QPointF(2, -5));
				body.lineTo(sp + QPointF(2, 5));
				body.lineTo(sp + QPointF(-1.5, 2));
				body.lineTo(sp + QPointF(-4, 2));
				body.closeSubpath();
				p.drawPath(body);
				p.setBrush(Qt::NoBrush);
				p.setPen(QPen(c.link, 1.3, Qt::SolidLine, Qt::RoundCap));
				for (int i = 1; i <= 3; i++) {
					const qreal r = 2.5 * i + 1.5;
					p.drawArc(QRectF(sp.x() + 2 - r, sp.y() - r, 2 * r, 2 * r), -45 * 16, 90 * 16);
				}
				p.setPen(Qt::NoPen);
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

enum class Glyph { Video, Cc, Phone, Link, Fresh, Person, People, Lines };

// A head and shoulders round `at`.
static void person(QPainter &p, const QPointF &at, qreal k)
{
	p.drawEllipse(at + QPointF(0, -3.8 * k), 2.9 * k, 2.9 * k);
	QPainterPath body(at + QPointF(-5.4 * k, 6.4 * k));
	body.cubicTo(at + QPointF(-5.4 * k, 0.2 * k), at + QPointF(5.4 * k, 0.2 * k), at + QPointF(5.4 * k, 6.4 * k));
	body.closeSubpath();
	p.drawPath(body);
}

// One of them, in a square of 30 at the painter's origin.
void drawGlyph(QPainter &p, Glyph glyph, const QColor &colour)
{
	const QPen pen(colour, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	switch (glyph) {
	case Glyph::Video:
		// A video, and the captions on it.
		p.drawRoundedRect(QRectF(6.5, 8, 17, 14), 3, 3);
		p.setPen(QPen(colour, 0.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(colour);
		p.drawPolygon(QPolygonF{{13.2, 10.9}, {17.8, 13.6}, {13.2, 16.3}});
		p.setPen(Qt::NoPen);
		p.drawRoundedRect(QRectF(10, 18, 10, 1.8), 0.9, 0.9);
		break;
	case Glyph::Cc: {
		p.drawRoundedRect(QRectF(6.5, 9.5, 17, 12), 3, 3);
		QFont f = pxFont(8, QFont::Black);
		p.setFont(f);
		p.setPen(colour);
		p.drawText(QRectF(6.5, 9.5, 17, 12), Qt::AlignCenter, QStringLiteral("CC"));
		break;
	}
	case Glyph::Link: {
		// Two links of a chain, on a slant: one, and itself turned round.
		QPainterPath link(QPointF(-2, 1));
		link.arcTo(QRectF(-3.00, -6.99, 10, 10), -143.2, 98.2);
		link.lineTo(8.54, -1.46);
		link.arcTo(QRectF(-0.06, -9.93, 10, 10), -44.0, 178.0);
		link.lineTo(-0.25, -6.82);
		p.save();
		p.translate(15, 15);
		p.scale(0.78, 0.78);
		p.setPen(QPen(colour, 1.5 / 0.78, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.drawPath(link);
		p.rotate(180);
		p.drawPath(link);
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
	case Glyph::Person:
		person(p, QPointF(15, 15), 1);
		break;
	case Glyph::People:
		person(p, QPointF(12.6, 15), 0.92);
		person(p, QPointF(20.4, 16), 0.68);
		break;
	case Glyph::Lines:
		p.drawLine(QPointF(9, 11), QPointF(21, 11));
		p.drawLine(QPointF(9, 15), QPointF(21, 15));
		p.drawLine(QPointF(9, 19), QPointF(16.5, 19));
		break;
	}
}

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
		drawGlyph(p, glyph, colour);
	}

private:
	Glyph glyph;
	QColor colour;
	bool dark;
};

// A few lines of a transcript, as a choice makes them: a flag before each,
// or the speaker's label over it. Decoration: what it shows is said in words
// beside it.
class Example : public QWidget {
public:
	struct Line {
		QString flag, speaker;
		QColor colour;
		QString words;
	};
	Example(const Pal &pal, const QList<Line> &said, QWidget *parent = nullptr) : QWidget(parent), c(pal), lines(said)
	{
		int h = 0;
		for (const Line &l : lines)
			h += l.speaker.isEmpty() ? LINE : LABEL + LINE;
		setFixedHeight(h);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		Mirror mirror(p, this);
		p.setPen(Qt::NoPen);
		p.setBrush(alpha(c.fg, 36));
		p.drawRoundedRect(QRectF(0, 0, 2, height()), 1, 1);
		const qreal left = 14;
		qreal y = 0;
		for (const Line &l : lines) {
			qreal x = left;
			if (!l.speaker.isEmpty()) {
				const QFont f = pxFont(11, QFont::DemiBold);
				const qreal w = QFontMetricsF(f).horizontalAdvance(l.speaker);
				const QRectF pill(left, y + 2, 22 + w + 10, 20);
				p.setPen(Qt::NoPen);
				p.setBrush(alpha(l.colour, c.dark ? 56 : 30));
				p.drawRoundedRect(pill, 10, 10);
				p.setBrush(l.colour);
				p.drawEllipse(QPointF(pill.left() + 10, pill.center().y()), 7, 7);
				p.setFont(pxFont(9, QFont::Bold));
				p.setPen(c.onAccent);
				mirror.text(QRectF(pill.left() + 3, pill.top(), 14, 20), Qt::AlignCenter, l.speaker.left(1));
				p.setFont(f);
				p.setPen(c.fg);
				mirror.text(QRectF(pill.left() + 22, pill.top(), w + 8, 20), Qt::AlignLeft | Qt::AlignVCenter, l.speaker);
				y += LABEL;
			}
			if (!l.flag.isEmpty()) {
				p.setFont(pxFont(15));
				p.setPen(c.fg);
				mirror.upright(QRectF(x - 1, y, 20, LINE), [&](const QRectF &box) { drawFlag(p, box, l.flag); });
				x += 28;
			}
			const QFont f = pxFont(13);
			p.setFont(f);
			p.setPen(alpha(c.fg, 225));
			const qreal room = width() - x;
			// Its own direction, whichever way the window is laid out: a full
			// stop stays at its end.
			mirror.text(QRectF(x, y, room, LINE), Qt::AlignLeft | Qt::AlignVCenter,
				    QChar(0x2066) + QFontMetricsF(f).elidedText(l.words, Qt::ElideRight, room) + QChar(0x2069));
			y += LINE;
		}
	}

private:
	static constexpr int LINE = 23, LABEL = 24;
	Pal c;
	QList<Line> lines;
};

// Before a note: a tick, or a ring with an i in the colour of a caution.
class Sign : public QWidget {
public:
	Sign(const QColor &col, bool tick, QWidget *parent = nullptr) : QWidget(parent), colour(col), good(tick) { setFixedSize(14, 18); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(QPen(colour, good ? 1.8 : 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		if (good) {
			p.drawPolyline(QPolygonF{{2.5, 9.5}, {5.6, 12.6}, {11.5, 5.6}});
			return;
		}
		p.drawEllipse(QPointF(7, 9), 5.6, 5.6);
		p.drawLine(QPointF(7, 8.6), QPointF(7, 11.6));
		p.setPen(Qt::NoPen);
		p.setBrush(colour);
		p.drawEllipse(QPointF(7, 6.2), 0.95, 0.95);
	}

private:
	QColor colour;
	bool good;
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

enum class Page { Captions, Broadcasts, Spoken, Speakers };

class Guide : public QDialog {
public:
	// `automatic`, `broadcast`: the Spoken page's (showSpokenGuide).
	Guide(QWidget *from, QWidget *over, Page page, bool automatic = false, bool broadcast = false);
	// The Spoken page's other choice was made.
	std::function<void()> otherChosen;

protected:
	void paintEvent(QPaintEvent *) override;
	void mousePressEvent(QMouseEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void showEvent(QShowEvent *e) override;
	bool eventFilter(QObject *o, QEvent *e) override;

private:
	QWidget *card(const CaptionsGuideCopy::Kind &k, Glyph g, const QColor &col);
	// The three in one table: what each is, and where its captions go.
	QWidget *table(const CaptionsGuideCopy &t, bool narrow);
	// A choice of a setting: what it is, how it looks, what to know of it.
	QWidget *choice(const SettingGuideCopy::Choice &t, Glyph g, const QList<Example::Line> &example);
	void place();

	Pal c;
	QPointer<QWidget> over;
	QWidget *panel = nullptr, *body = nullptr, *header = nullptr, *footer = nullptr;
	QScrollArea *scroll = nullptr;
	QPushButton *gotIt = nullptr, *other = nullptr;
	QBoxLayout *buttons = nullptr;
	QString metaStyle;
	QColor caution;
	// The captions guide side by side (the diagram left, the cards in a
	// grid right) when the window is wide enough; else one column.
	bool wide = false;
	// The page's text size (OBS's theme sets it), in points.
	qreal basePt = 13;
	QString size(qreal k) const { return QStringLiteral("font-size: %1pt;").arg(basePt * k, 0, 'f', 1); }
};

// WIDE_W: the panel's width side by side; WIDE_AT: the window width from
// which it goes side by side (narrower, the panel takes what there is).
constexpr int PANEL_W = 440, WIDE_W = 980, WIDE_AT = 860, PAD = 20, RADIUS = 18;

QWidget *Guide::table(const CaptionsGuideCopy &t, bool narrow)
{
	auto *f = new QFrame;
	f->setProperty("role", "guideCard");
	auto *g = new QGridLayout(f);
	g->setContentsMargins(14, 10, 10, 12);
	g->setHorizontalSpacing(12);
	g->setVerticalSpacing(0);
	const int tickW = narrow ? 60 : 78;
	g->setColumnStretch(1, 1);
	for (int col = 2; col <= 4; col++)
		g->setColumnMinimumWidth(col, tickW);

	// The heads, over the three columns of ticks.
	const QString heads[] = {t.columns.stream, t.columns.recording, t.columns.chooses};
	for (int i = 0; i < 3; i++) {
		auto *h = new QLabel(for_capitals(heads[i]));
		QFont hf = h->font();
		hf.setCapitalization(QFont::AllUppercase);
		hf.setLetterSpacing(QFont::AbsoluteSpacing, letter_space(0.6));
		hf.setWeight(QFont::DemiBold);
		h->setFont(hf);
		h->setWordWrap(true);
		h->setAlignment(Qt::AlignCenter);
		h->setFixedWidth(tickW);
		h->setStyleSheet(QStringLiteral("color: %1; %2").arg(c.muted.name(), size(0.72)));
		g->addWidget(h, 0, 2 + i, Qt::AlignBottom | Qt::AlignHCenter);
	}

	struct Row {
		const CaptionsGuideCopy::Kind &k;
		Glyph glyph;
		QColor col;
	};
	// In the dock's order.
	const Row rows[] = {{t.onVideo, Glyph::Video, c.onVideo},
			    {t.cc, Glyph::Cc, c.cc},
			    {t.link, Glyph::Link, c.link}};
	int r = 1;
	for (const Row &row : rows) {
		// A hairline between rows.
		auto *line = new QFrame;
		line->setFixedHeight(1);
		line->setStyleSheet(QStringLiteral("background: %1; border: none;").arg(rgba(c.fg, 20)));
		g->addWidget(line, r++, 0, 1, 5);
		g->setRowMinimumHeight(r - 1, 1);

		// The badge level with the name (the text's top margin).
		auto *badgeBox = new QWidget;
		auto *bb = new QVBoxLayout(badgeBox);
		bb->setContentsMargins(0, 8, 0, 0);
		auto *badge = new Badge(row.glyph, row.col, c.dark, badgeBox);
		bb->addWidget(badge);
		bb->addStretch(1);
		g->addWidget(badgeBox, r, 0, Qt::AlignTop);
		auto *text = new QWidget;
		auto *v = new QVBoxLayout(text);
		v->setContentsMargins(0, 10, 0, 10);
		v->setSpacing(2);
		auto *name = new QLabel(row.k.name);
		QFont nf = name->font();
		nf.setWeight(QFont::DemiBold);
		name->setFont(nf);
		name->setWordWrap(true); // "Closed captions (CC)", in the narrow panel
		name->setStyleSheet(QStringLiteral("color: %1;").arg(row.col.name()));
		v->addWidget(name);
		auto *body = new QLabel(row.k.body);
		body->setWordWrap(true);
		body->setStyleSheet(QStringLiteral("color: %1; %2").arg(rgba(c.fg, c.dark ? 205 : 215), size(0.92)));
		v->addWidget(body);
		if (!row.k.note.isEmpty()) {
			auto *note = new QLabel(row.k.note);
			note->setWordWrap(true);
			note->setStyleSheet(QStringLiteral("color: %1; %2").arg(c.muted.name(), size(0.85)));
			v->addWidget(note);
		}
		g->addWidget(text, r, 1);

		const bool ticks[] = {row.k.stream, row.k.recording, row.k.chooses};
		for (int i = 0; i < 3; i++) {
			auto *cell = new QLabel(ticks[i] ? QStringLiteral("✓") : QStringLiteral("—"));
			cell->setAlignment(Qt::AlignCenter);
			cell->setFixedWidth(tickW);
			QFont cf = cell->font();
			cf.setWeight(ticks[i] ? QFont::Bold : QFont::Normal);
			cell->setFont(cf);
			cell->setStyleSheet(QStringLiteral("color: %1; %2")
						    .arg(ticks[i] ? row.col.name() : rgba(c.muted, 140), size(ticks[i] ? 1.15 : 1.0)));
			cell->setAccessibleName(QStringLiteral("%1: %2").arg(heads[i], ticks[i] ? t.columns.yes : t.columns.no));
			g->addWidget(cell, r, 2 + i, Qt::AlignCenter);
		}
		r++;
	}
	f->setAccessibleName(t.title);
	return f;
}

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

	auto *name = new QLabel(for_capitals(k.name));
	QFont nf = name->font();
	nf.setCapitalization(QFont::AllUppercase);
	nf.setLetterSpacing(QFont::AbsoluteSpacing, letter_space(0.8));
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

QWidget *Guide::choice(const SettingGuideCopy::Choice &t, Glyph g, const QList<Example::Line> &example)
{
	auto *w = new QWidget;
	auto *h = new QHBoxLayout(w);
	h->setContentsMargins(0, 0, 0, 0);
	h->setSpacing(12);
	h->addWidget(new Badge(g, c.onVideo, c.dark, w), 0, Qt::AlignTop);
	auto *v = new QVBoxLayout;
	v->setSpacing(0);
	h->addLayout(v, 1);
	auto *name = new QLabel(t.name);
	QFont nf = name->font();
	nf.setWeight(QFont::DemiBold);
	name->setFont(nf);
	name->setWordWrap(true);
	v->addWidget(name);
	auto says = [this](const QString &words) {
		auto *l = new QLabel(words);
		l->setWordWrap(true);
		l->setStyleSheet(QStringLiteral("color: %1;").arg(c.muted.name()));
		return l;
	};
	v->addSpacing(2);
	v->addWidget(says(t.body));
	v->addSpacing(8);
	v->addWidget(new Example(c, example, w));
	bool first = true;
	for (const auto &[words, good] : {qMakePair(t.good, true), qMakePair(t.mind, false)}) {
		if (words.isEmpty())
			continue;
		v->addSpacing(first ? 8 : 4);
		first = false;
		auto *row = new QHBoxLayout;
		row->setSpacing(8);
		row->addWidget(new Sign(good ? c.onVideo : caution, good, w), 0, Qt::AlignTop);
		row->addWidget(says(words), 1);
		v->addLayout(row);
	}
	return w;
}

Guide::Guide(QWidget *from, QWidget *overWidget, Page page, bool automatic, bool broadcast)
	: QDialog(overWidget, Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
	  c(Pal::of(from)),
	  over(overWidget)
{
	const CaptionsGuideCopy t = CaptionsGuideCopy::get();
	const BroadcastGuideCopy b = BroadcastGuideCopy::get();
	const bool broadcasts = page == Page::Broadcasts, setting = page == Page::Spoken || page == Page::Speakers;
	const SettingGuideCopy s = page == Page::Spoken     ? SettingGuideCopy::spoken(automatic, broadcast)
				   : page == Page::Speakers ? SettingGuideCopy::speakers()
							    : SettingGuideCopy();
	const QString title = setting ? s.title : broadcasts ? b.title : t.title, intro = setting ? s.intro : broadcasts ? b.intro : t.intro;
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
	caution = QColor(theme.warn);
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

	wide = page == Page::Captions && over && over->window()->width() >= WIDE_AT + 32;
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
	if (!intro.isEmpty()) {
		auto *introLabel = new QLabel(intro);
		introLabel->setWordWrap(true);
		introLabel->setStyleSheet(QStringLiteral("color: %1;").arg(c.muted.name()));
		bv->addWidget(introLabel);
		bv->addSpacing(GAP_FIELD);
	}
	if (page == Page::Spoken) {
		const Example::Line hello{QStringLiteral("🇬🇧"), QString(), QColor(), QStringLiteral("Good morning, everyone.")};
		bv->addWidget(choice(s.choices[0], Glyph::Person,
				     {hello, {QStringLiteral("🇬🇧"), QString(), QColor(), QStringLiteral("Shall we begin?")}}));
		bv->addSpacing(GAP_FIELD);
		bv->addWidget(choice(s.choices[1], Glyph::People,
				     {hello,
				      {QStringLiteral("🇪🇸"), QString(), QColor(), QStringLiteral("Buenos días a todos.")},
				      {QStringLiteral("🇯🇵"), QString(), QColor(), QStringLiteral("皆さん、おはようございます。")}}));
		bv->addSpacing(GAP_FIELD);
		auto *foot = new QLabel(s.foot);
		foot->setWordWrap(true);
		foot->setStyleSheet(QStringLiteral("color: %1;").arg(c.muted.name()));
		bv->addWidget(foot);
	} else if (page == Page::Speakers) {
		const QColor maria = c.onVideo, john = c.dark ? QColor("#f0907c") : QColor("#c0341d");
		const QString hello = QStringLiteral("Good morning, everyone."), begin = QStringLiteral("Shall we begin?");
		bv->addWidget(choice(s.choices[0], Glyph::People,
				     {{QString(), QStringLiteral("Maria"), maria, begin},
				      {QString(), QStringLiteral("John"), john, QStringLiteral("Yes, I’m ready.")}}));
		bv->addSpacing(GAP_FIELD);
		bv->addWidget(choice(s.choices[1], Glyph::Person, {{QString(), QStringLiteral("Maria"), maria, hello}}));
		bv->addSpacing(GAP_FIELD);
		bv->addWidget(choice(s.choices[2], Glyph::Lines, {{QString(), QString(), QColor(), hello + QLatin1Char(' ') + begin}}));
		bv->addStretch(1);
	} else if (broadcasts) {
		bv->addWidget(card(b.page, Glyph::Link, c.link));
		bv->addSpacing(8);
		bv->addWidget(card(b.live, Glyph::Phone, c.link));
		bv->addSpacing(8);
		bv->addWidget(card(b.without, Glyph::Fresh, c.muted));
	} else if (wide) {
		// The table first (the decision), the picture beside it.
		auto *row = new QHBoxLayout;
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(GAP_FIELD);
		row->addWidget(table(t, false), 3, Qt::AlignTop);
		auto *diagram = new Diagram(c, t, body);
		diagram->setMaximumWidth(400);
		diagram->setMinimumWidth(300);
		row->addWidget(diagram, 2, Qt::AlignTop);
		bv->addLayout(row);
	} else {
		bv->addWidget(table(t, true));
		bv->addSpacing(GAP_FIELD);
		auto *diagram = new Diagram(c, t, body);
		diagram->setMaximumWidth(400);
		bv->addWidget(diagram, 0, Qt::AlignHCenter);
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

	// Got it; or the other choice, and keeping this one.
	footer = new QWidget;
	auto *fh = buttons = new QBoxLayout(QBoxLayout::LeftToRight, footer);
	fh->setContentsMargins(PAD, 14, PAD, PAD);
	fh->setSpacing(8);
	fh->addStretch(1);
	if (!s.other.isEmpty()) {
		other = new QPushButton(s.other);
		other->setProperty("role", "secondary");
		other->setCursor(Qt::PointingHandCursor);
		other->setAutoDefault(false);
		other->setFocusPolicy(Qt::StrongFocus);
		connect(other, &QPushButton::clicked, this, [this]() {
			accept();
			if (otherChosen)
				otherChosen();
		});
		fh->addWidget(other);
	}
	gotIt = new QPushButton(s.keep.isEmpty() ? t.button.close : s.keep);
	gotIt->setProperty("role", "primary");
	gotIt->setMinimumWidth(120);
	gotIt->setCursor(Qt::PointingHandCursor);
	gotIt->setDefault(true);
	gotIt->setAutoDefault(true);
	gotIt->setFocusPolicy(Qt::StrongFocus);
	connect(gotIt, &QPushButton::clicked, this, &QDialog::accept);
	fh->addWidget(gotIt);
	pv->addWidget(footer);

	if (other) {
		setTabOrder(x, other);
		setTabOrder(other, gotIt);
	} else {
		setTabOrder(x, gotIt);
	}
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
	// Two buttons too long for one line stand one over the other.
	if (other)
		buttons->setDirection(other->sizeHint().width() + 8 + gotIt->sizeHint().width() > w - 2 * PAD ? QBoxLayout::TopToBottom
													      : QBoxLayout::LeftToRight);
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

void drawCaptionIcon(QPainter &p, const QRectF &box, CaptionKind kind, const QColor &colour)
{
	const Glyph glyph = kind == CaptionKind::OnVideo ? Glyph::Video : kind == CaptionKind::ClosedCaptions ? Glyph::Cc : Glyph::Link;
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.translate(box.center());
	p.scale(box.width() / 18, box.width() / 18); // the widest of them is 17 of the 30
	p.translate(-15, -15);
	drawGlyph(p, glyph, colour);
	p.restore();
}

static QDialog *open(Guide *g)
{
	g->show();
	g->raise();
	g->activateWindow();
	return g;
}

QDialog *showCaptionsGuide(QWidget *from, QWidget *over)
{
	return open(new Guide(from, over ? over : from->window(), Page::Captions));
}

QDialog *showBroadcastGuide(QWidget *from, QWidget *over)
{
	return open(new Guide(from, over ? over : from->window(), Page::Broadcasts));
}

QDialog *showSpokenGuide(QWidget *from, QWidget *over, bool automatic, bool broadcast, const std::function<void()> &other)
{
	auto *g = new Guide(from, over ? over : from->window(), Page::Spoken, automatic, broadcast);
	g->otherChosen = other;
	return open(g);
}

QDialog *showSpeakersGuide(QWidget *from, QWidget *over)
{
	return open(new Guide(from, over ? over : from->window(), Page::Speakers));
}

} // namespace ui
