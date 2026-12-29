#include "spoken-choice.hpp"

#include "mirror.hpp"
#include "spoken-language.hpp"
#include "ui.hpp"

#include <QEasingCurve>
#include <QEvent>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRadioButton>
#include <QStyle>
#include <QTextLayout>
#include <QTimerEvent>
#include <QtMath>

#include <optional>

#if defined(Q_OS_MACOS)
#include <objc/message.h>
#include <objc/runtime.h>
#elif defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <QCoreApplication>
#include <QProcess>
#endif

namespace ui {

// ---------------------------------------------------------------- flags

#ifdef Q_OS_MACOS
static bool flag_pictures = false;
#else
static bool flag_pictures = true;
#endif

void setFlagPictures(bool on)
{
	flag_pictures = on;
}

void drawFlag(QPainter &p, const QRectF &box, const QString &emoji)
{
	if (flag_pictures) {
		static QHash<QString, QPixmap> read;
		const QString country = flag_country(emoji);
		if (!country.isEmpty() && !read.contains(country))
			read.insert(country, QPixmap(QStringLiteral(":/vocalstack/country/%1.png").arg(country)));
		const QPixmap picture = read.value(country);
		if (!picture.isNull()) {
			// As large as an emoji's flag is in the same font size.
			const qreal w = qRound(QFontInfo(p.font()).pixelSize() * 1.06), h = qRound(w * 2 / 3);
			const QRectF at(qRound(box.center().x() - w / 2), qRound(box.center().y() - h / 2), w, h);
			QPainterPath edge;
			edge.addRoundedRect(at, 2, 2);
			p.save();
			p.setRenderHint(QPainter::SmoothPixmapTransform);
			p.setClipPath(edge, Qt::IntersectClip);
			p.drawPixmap(at, picture, QRectF(picture.rect()));
			p.restore();
			// A white flag's edge, on a light page.
			p.save();
			p.setPen(QPen(QColor(128, 128, 128, 90), 0.75));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(at.adjusted(0.375, 0.375, -0.375, -0.375), 2, 2);
			p.restore();
			return;
		}
	}
	p.drawText(box, Qt::AlignCenter | Qt::TextDontClip, emoji);
}

// ---------------------------------------------------------------- motion

static std::optional<bool> told_still;

void setStill(bool on)
{
	told_still = on;
}

// Whether the system asks for less motion.
bool still()
{
	if (told_still)
		return *told_still;
#if defined(Q_OS_MACOS)
	// [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion]
	const Class workspace = objc_getClass("NSWorkspace");
	if (!workspace)
		return false;
	const id shared = reinterpret_cast<id (*)(Class, SEL)>(objc_msgSend)(workspace, sel_registerName("sharedWorkspace"));
	return reinterpret_cast<BOOL (*)(id, SEL)>(objc_msgSend)(shared, sel_registerName("accessibilityDisplayShouldReduceMotion"));
#elif defined(Q_OS_WIN)
	BOOL animated = TRUE;
	return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animated, 0) && !animated;
#else
	// GNOME's setting, which KDE's own is copied to. Asked for once; where
	// there is no such setting, nothing asks for less.
	static bool less = false, asked = false;
	if (!asked) {
		asked = true;
		auto *ask = new QProcess(qApp);
		QObject::connect(ask, &QProcess::finished, ask, [ask]() {
			less = ask->readAllStandardOutput().trimmed() == "false";
			ask->deleteLater();
		});
		QObject::connect(ask, &QProcess::errorOccurred, ask, &QObject::deleteLater);
		ask->start(QStringLiteral("gsettings"), {QStringLiteral("get"), QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("enable-animations")});
	}
	return less;
#endif
}

// ---------------------------------------------------------------- the parts pressed

namespace {

// What takes the clicks and the keys; SpokenChoice paints them all, as one.
class Half : public QRadioButton {
public:
	using QRadioButton::QRadioButton;
	QSize sizeHint() const override { return QSize(1, 1); }
	QSize minimumSizeHint() const override { return QSize(1, 1); }

protected:
	bool hitButton(const QPoint &at) const override { return rect().contains(at); }
	void paintEvent(QPaintEvent *) override {}
};

class Other : public QAbstractButton {
public:
	using QAbstractButton::QAbstractButton;

protected:
	void paintEvent(QPaintEvent *) override {}
};

constexpr int ONE = 0, ANY = 1;
// One half's rows, at the size the design is drawn in: the middle of its
// name, of the line under it, of the three lines, and its whole height.
constexpr qreal NAME_Y = 23, UNDER_Y = 56, LINE_Y[3] = {80.5, 99.5, 118.5}, HALF_H = 140;
constexpr qreal BUTTON_H = 26, INSET = 5, RADIUS = 20;
// The lines as speech: how far each goes, and its words by their widths.
constexpr qreal LINE_TO[3] = {0.92, 0.74, 0.84};
const QList<int> LINE_WORDS[3] = {{5, 3, 7, 4}, {3, 6, 4}, {6, 4, 3, 5}};
// The lines keep the look they have side by side where there is more room.
constexpr qreal LINE_MOST = 150;
// The one word of the last line on Auto detect, before "+97 more".
constexpr qreal SHORT_LINE = 34;
// The three bars by Auto detect's wait, as sound comes in: they rise in turn
// from their feet, once, and rest at different heights.
constexpr qreal BAR_W = 3, BAR_GAP = 2, BAR_H[3] = {5, 9, 6};
constexpr int BAR_MS = 350, BAR_LATER_MS = 150, BARS_MS = BAR_MS + 2 * BAR_LATER_MS, BAR_FRAME_MS = 16;

// How far up a bar is `ms` after they began: 0 to 1, and a little past it.
qreal bar_at(int bar, qint64 ms)
{
	static const QEasingCurve ease = []() {
		QEasingCurve c(QEasingCurve::BezierSpline);
		c.addCubicBezierSegment(QPointF(0.2, 0.7), QPointF(0.2, 1.3), QPointF(1, 1));
		return c;
	}();
	return ease.valueForProgress(qBound(0.0, qreal(ms - bar * BAR_LATER_MS) / BAR_MS, 1.0));
}

// Words on as many lines as they need in `room`.
QSizeF wrapped(const QFont &f, const QString &words, qreal room)
{
	return QFontMetricsF(f).boundingRect(QRectF(0, 0, room, 100000), Qt::TextWordWrap, words).size();
}

int lines_of(const QFont &f, const QString &words, qreal room)
{
	return qMax(1, qRound(wrapped(f, words, room).height() / QFontMetricsF(f).lineSpacing()));
}

QColor with(QColor c, int a)
{
	c.setAlpha(a);
	return c;
}

QColor from(const QString &rgb)
{
	const QStringList v = rgb.split(',');
	return QColor(v.value(0).toInt(), v.value(1).toInt(), v.value(2).toInt());
}

} // namespace

// ---------------------------------------------------------------- the choice

// What each means, for a screen reader, in the words of the window that shows
// it (showSpokenGuide).
static QString one_says()
{
	return SpokenChoice::tr("The right language from the first line.") + QLatin1Char(' ') + SpokenChoice::tr("Other languages may come out wrong.");
}

static QString any_says()
{
	return SpokenChoice::tr("Follows people from language to language.") + QLatin1Char(' ') +
	       SpokenChoice::tr("Needs a moment at the start. The first lines may be corrected.");
}

SpokenChoice::SpokenChoice(const QString &what, QWidget *parent)
	: QWidget(parent),
	  one(new Half(this)),
	  any(new Half(this)),
	  other(new Other(this)),
	  name(what)
{
	setAccessibleName(name);
	one->setAccessibleName(tr("One language"));
	one->setAccessibleDescription(one_says());
	any->setAccessibleName(tr("Auto detect"));
	any->setAccessibleDescription(any_says());
	any->setChecked(true);
	for (QAbstractButton *b : QList<QAbstractButton *>{one, any, other}) {
		b->setCursor(Qt::PointingHandCursor);
		b->setFocusPolicy(Qt::TabFocus); // no ring for a click
		b->setAttribute(Qt::WA_Hover);
		b->installEventFilter(this);
	}
	other->raise();
	setTabOrder(one, other);
	setTabOrder(other, any);
	connect(one, &QAbstractButton::toggled, this, [this](bool oneLanguage) {
		update();
		if (!oneLanguage)
			rise(); // Auto detect was chosen
	});
	// By hand only (setValue makes no click).
	connect(one, &QAbstractButton::clicked, this, [this]() { emit changed(value()); });
	connect(any, &QAbstractButton::clicked, this, [this]() { emit changed(value()); });
	connect(other, &QAbstractButton::clicked, this, &SpokenChoice::languageAsked);
	// Preferred: Fixed would hold the height it has at another width.
	QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	policy.setHeightForWidth(true);
	setSizePolicy(policy);
	setLanguage(lang);
}

void SpokenChoice::setLanguages(const QList<QPair<QString, QString>> &l, const QHash<QString, QString> &f)
{
	languages = l;
	flags = f;
	setLanguage(lang); // by its name now
}

void SpokenChoice::setValue(const QString &code)
{
	if (!code.isEmpty())
		setLanguage(code);
	(code.isEmpty() ? any : one)->setChecked(true);
	update();
}

void SpokenChoice::choose(bool oneLanguage)
{
	(oneLanguage ? one : any)->click();
}

QString SpokenChoice::value() const
{
	return one->isChecked() ? lang : QString();
}

void SpokenChoice::setLanguage(const QString &code)
{
	if (!code.isEmpty())
		lang = code;
	other->setAccessibleName(QStringLiteral("%1: %2").arg(name, languageName()));
	place();
	update();
}

QWidget *SpokenChoice::languageButton() const
{
	return other;
}

// ---------------------------------------------------------------- what it says

QString SpokenChoice::languageName() const
{
	for (const auto &[says, code] : languages)
		if (code == lang)
			return says;
	return lang.toUpper(); // until the list has come
}

QStringList SpokenChoice::flagsShown() const
{
	return spoken_flags(lang, flags);
}

QString SpokenChoice::moreText() const
{
	const int more = int(languages.size() - flagsShown().size());
	return more > 0 ? tr("+%1 more").arg(more) : QString();
}

QFont SpokenChoice::wordsFont(qreal by, int weight) const
{
	QFont f = font();
	scaleFont(f, by);
	f.setWeight(QFont::Weight(weight));
	return f;
}

// A font for words that must show whole: a little smaller where the dock is too
// narrow for them (a long translation, OBS's larger font sizes).
QFont SpokenChoice::fitted(QFont f, const QString &words, qreal room) const
{
	const qreal asks = QFontMetricsF(f).horizontalAdvance(words);
	if (asks > room && asks > 0)
		scaleFont(f, qMax(0.78, room / asks * 0.99));
	return f;
}

// That of the line under Auto detect's name (the wait's): whole words, on more lines where they need them; smaller only
// for one word too long for a line.
QFont SpokenChoice::waitFont(const QString &says, qreal room) const
{
	QFont f = wordsFont(0.93, QFont::Medium);
	const qreal asks = wrapped(f, says, 1).width();
	if (asks > room && asks > 0)
		scaleFont(f, qMax(0.78, room / asks * 0.99));
	return f;
}

// How many lines the line under Auto detect's name takes, whichever of its
// two it says.
int SpokenChoice::underLines(qreal room) const
{
	int most = 1;
	for (const QString &says : {tr("Needs a moment to start"), tr("Multiple Languages")})
		most = qMax(most, lines_of(waitFont(says, room), says, room));
	return most;
}

// ---------------------------------------------------------------- where things are

SpokenChoice::Plan SpokenChoice::plan(int width) const
{
	Plan at;
	// Drawn for words of 13.5 px; larger ones (OBS's own font setting) take
	// everything with them.
	at.scale = qMax(1.0, QFontInfo(font()).pixelSize() / 13.5);
	const QFontMetricsF names(wordsFont(1, QFont::DemiBold)), least(wordsFont(0.89, QFont::Medium));
	const QFont waiting = wordsFont(0.93, QFont::Medium);
	const QString waits = tr("Needs a moment to start");
	// Before the list has come, room for what it will say.
	const QString more = languages.isEmpty() ? tr("+%1 more").arg(97) : moreText();
	const qreal words = qMax(qMax(names.horizontalAdvance(tr("One language")), names.horizontalAdvance(tr("Auto detect"))),
				 qMax(qMax(wrapped(waiting, waits, 1).width(), wrapped(waiting, tr("Multiple Languages"), 1).width()),
				      more.isEmpty() ? 0 : (SHORT_LINE + 8) * at.scale + least.horizontalAdvance(more)));
	const qreal common = commonNames();
	struct Room {
		qreal pad, gap, col;
		qreal flag, px, name, after, edge;
	};
	static const Room wide{18, 8, 20, 17, 16, 31, 22, 8}, normal{14, 6, 18, 17, 16, 31, 22, 8}, tight{12, 5, 17, 13.5, 14, 24, 16, 5.5};
	auto take = [&at](const Room &r) {
		const qreal s = at.scale;
		at.pad = r.pad * s;
		at.gap = r.gap * s;
		at.col = r.col * s;
		at.button = {r.flag * s, r.px * s, r.name * s, r.after * s, r.edge * s};
	};
	auto fits = [&at, words, common]() {
		return at.room() >= words && at.button.name + common + at.button.after <= at.half.width() - at.text() - at.button.edge;
	};
	// The wait on two lines at most side by side: more would leave One
	// language's half with a hole.
	auto grow = [this, &at, &waiting]() {
		const int lines = underLines(at.room());
		at.grow = qCeil((lines - 1) * QFontMetricsF(waiting).lineSpacing());
		return lines;
	};
	for (const Room &r : {wide, normal, tight}) {
		take(r);
		at.half = QSizeF(width / 2.0, qCeil(HALF_H * at.scale));
		if (fits() && grow() <= 2)
			return at;
	}
	at.stacked = true;
	for (const Room &r : {normal, tight}) {
		take(r);
		at.half = QSizeF(width, qCeil(HALF_H * at.scale));
		if (fits())
			break;
	}
	grow();
	return at;
}

// The room the names of the languages most often spoken need: side by side,
// those are never cut, whichever is chosen. (Longer ones end in "…".)
qreal SpokenChoice::commonNames() const
{
	static const QStringList common{"en", "es", "pt", "fr", "de", "it", "nl", "pl", "ro", "ru", "uk", "tr",
					"ar", "hi", "id", "vi", "th", "zh", "ja", "ko"};
	const QFontMetricsF fm(wordsFont(0.96, QFont::Medium));
	qreal widest = 0;
	for (const auto &[says, code] : languages)
		if (common.contains(code))
			widest = qMax(widest, fm.horizontalAdvance(says));
	return widest > 0 ? widest : fm.horizontalAdvance(QStringLiteral("Vietnamese"));
}

QRectF SpokenChoice::halfAt(const Plan &at, int which) const
{
	const QPointF from = which == ONE ? QPointF() : at.stacked ? QPointF(0, at.half.height()) : QPointF(at.half.width(), 0);
	return QRectF(from, at.half + QSizeF(0, at.grown(which)));
}

// The bars, by the first line of the wait, with room to rise a little past
// their heights (left to right).
QRectF SpokenChoice::barsAt(const Plan &at) const
{
	const QRectF half = halfAt(at, ANY);
	const QPointF mid(half.left() + at.pad + at.col / 2, half.top() + UNDER_Y * at.scale);
	return QRectF(mid - QPointF(8, 6) * at.scale, QSizeF(16, 12) * at.scale);
}

// The language's button: from the words' edge, as wide as it says, a little
// past the words' room where the name asks for it.
QRectF SpokenChoice::buttonAt(const Plan &at) const
{
	const qreal s = at.scale, h = BUTTON_H * s;
	const qreal asks = at.button.name + QFontMetricsF(wordsFont(0.96, QFont::Medium)).horizontalAdvance(languageName()) + at.button.after;
	const qreal most = at.half.width() - at.text() - at.button.edge;
	const QRectF half = halfAt(at, ONE);
	return QRectF(half.left() + at.text(), half.top() + UNDER_Y * s + at.grown(ONE) / 2 - h / 2, qMin(asks, most), h);
}

void SpokenChoice::place()
{
	const Plan at = plan(width());
	auto put = [this](QWidget *w, const QRectF &r) { w->setGeometry(QStyle::visualRect(layoutDirection(), rect(), r.toAlignedRect())); };
	put(one, halfAt(at, ONE));
	put(any, halfAt(at, ANY));
	// A little more to hit than is drawn.
	put(other, buttonAt(at).adjusted(0, -3, 0, 4));
}

int SpokenChoice::heightForWidth(int width) const
{
	const Plan at = plan(width);
	return int(at.half.height() * (at.stacked ? 2 : 1) + at.grow);
}

QSize SpokenChoice::sizeHint() const
{
	return QSize(300, heightForWidth(300));
}

QSize SpokenChoice::minimumSizeHint() const
{
	return QSize(140, int(plan(width()).half.height()));
}

QStringList SpokenChoice::cut() const
{
	const Plan at = plan(width());
	const QString more = moreText();
	const QFontMetricsF least(wordsFont(0.89, QFont::Medium));
	QStringList out;
	auto whole = [&](const QFont &f, const QString &words) {
		if (QFontMetricsF(fitted(f, words, at.room())).horizontalAdvance(words) > at.room() + 0.5)
			out << words;
	};
	whole(wordsFont(1, QFont::DemiBold), tr("One language"));
	whole(wordsFont(1, QFont::DemiBold), tr("Auto detect"));
	for (const QString &says : {tr("Needs a moment to start"), tr("Multiple Languages")})
		if (wrapped(waitFont(says, at.room()), says, 1).width() > at.room() + 0.5)
			out << says;
	if (!more.isEmpty() && (SHORT_LINE / 2 + 8) * at.scale + least.horizontalAdvance(more) > at.room() + 0.5)
		out << more;
	return out;
}

void SpokenChoice::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	place();
}

void SpokenChoice::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange || event->type() == QEvent::LayoutDirectionChange) {
		updateGeometry();
		place();
	}
	update();
}

// The bars rise once when the wait comes to be said, and only they are drawn again;
// where the system asks for less motion they are up at once.
void SpokenChoice::rise()
{
	rising.stop();
	if (waiting && any->isChecked() && isVisible() && !still()) {
		risen.start();
		rising.start(BAR_FRAME_MS, Qt::PreciseTimer, this);
	}
	update();
}

void SpokenChoice::setWaits(bool on)
{
	if (waiting == on)
		return;
	waiting = on;
	rise();
}

void SpokenChoice::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	rise();
}

void SpokenChoice::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	rising.stop();
}

void SpokenChoice::timerEvent(QTimerEvent *event)
{
	if (event->timerId() != rising.timerId()) {
		QWidget::timerEvent(event);
		return;
	}
	if (risen.elapsed() >= BARS_MS)
		rising.stop();
	update(QStyle::visualRect(layoutDirection(), rect(), barsAt(plan(width())).toAlignedRect()));
}

bool SpokenChoice::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::KeyPress && (watched == one || watched == any)) {
		// Any arrow goes to the other half, however the two stand (Qt's own
		// looks for one in that direction).
		const int key = static_cast<QKeyEvent *>(event)->key();
		if (key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Left || key == Qt::Key_Right) {
			QRadioButton *next = watched == one ? any : one;
			next->setFocus(Qt::TabFocusReason);
			next->click();
			return true;
		}
	}
	switch (event->type()) {
	case QEvent::Enter:
	case QEvent::Leave:
	case QEvent::HoverEnter:
	case QEvent::HoverLeave:
	case QEvent::FocusIn:
	case QEvent::FocusOut:
	case QEvent::MouseButtonPress:
	case QEvent::MouseButtonRelease:
		update();
		break;
	default:
		break;
	}
	return QWidget::eventFilter(watched, event);
}

// ---------------------------------------------------------------- drawn

void SpokenChoice::paintEvent(QPaintEvent *event)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	Mirror mirror(p, this);
	const Plan at = plan(width());
	const QColor fg = from(Theme::of(this).fgRgb);
	if (!isEnabled())
		p.setOpacity(0.5);
	// The outline of the dock's switches (Segmented), round both halves.
	const QRectF all(0, 0, width(), at.half.height() * (at.stacked ? 2 : 1) + at.grow);
	const qreal r = RADIUS * at.scale;
	p.setPen(QPen(with(fg, 26), 1));
	p.setBrush(with(fg, 13));
	p.drawRoundedRect(all.adjusted(0.5, 0.5, -0.5, -0.5), r, r);
	// While the bars rise, they alone: the other half is as it was.
	for (int which : {ONE, ANY})
		if (event->rect().intersects(QStyle::visualRect(layoutDirection(), rect(), halfAt(at, which).toAlignedRect())))
			paintHalf(p, at, which);
}

void SpokenChoice::paintHalf(QPainter &p, const Plan &at, int which)
{
	const Theme t = Theme::of(this);
	const QColor fg = from(t.fgRgb), brand(t.brand), brandRgb = from(t.brandRgb);
	Mirror mirror(p, this);
	const qreal s = at.scale, grown = at.grown(which);
	const QRadioButton *button = which == ONE ? one : any;
	const bool on = button->isChecked(), hot = button->underMouse() && !(which == ONE && other->underMouse());
	const QRectF half = halfAt(at, which);
	const qreal inset = INSET * s, round = (RADIUS - INSET) * s;
	const QRectF inside = half.adjusted(inset, inset, -inset, -inset);

	p.setPen(Qt::NoPen);
	if (on || button->hasFocus()) {
		p.setBrush(with(brandRgb, 31));
		p.drawRoundedRect(inside, round, round);
	}
	if (button->hasFocus()) {
		p.setPen(QPen(with(brandRgb, 210), 2));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(inside.adjusted(1, 1, -1, -1), round - 1, round - 1);
	}

	const qreal mid = half.left() + at.pad + at.col / 2, text = half.left() + at.text(), room = at.room();
	// Words from the text's edge, in the middle of a row; shortened at its end.
	auto say = [&](const QFont &f, const QColor &ink, const QString &words, qreal x, qreal y, qreal width) {
		const QFontMetricsF fm(f);
		p.setFont(f);
		p.setPen(ink);
		mirror.text(QRectF(x, half.top() + y - fm.height() / 2, width, fm.height()), Qt::AlignVCenter | Qt::TextDontClip,
			    fm.horizontalAdvance(words) > width + 0.5 ? fm.elidedText(words, Qt::ElideRight, width) : words);
	};
	auto flag = [&](const QString &emoji, qreal x, qreal y, qreal px) {
		QFont f = font();
		f.setPixelSize(qRound(px));
		p.setFont(f);
		p.setPen(fg);
		mirror.upright(QRectF(x - 14 * s, half.top() + y - 12 * s, 28 * s, 24 * s), [&](const QRectF &box) { drawFlag(p, box, emoji); });
	};

	// The radio button, and what this half is.
	const qreal ring = on ? 5 * s : 1.5 * s, dot = 8 * s - ring / 2;
	p.setPen(QPen(on || hot ? brand : with(fg, 115), ring));
	p.setBrush(Qt::NoBrush);
	p.drawEllipse(QPointF(mid, half.top() + NAME_Y * s), dot, dot);
	const QString what = which == ONE ? tr("One language") : tr("Auto detect");
	say(fitted(wordsFont(1, QFont::DemiBold), what, room), with(fg, on || hot ? 245 : 204), what, text, NAME_Y * s, room);

	if (which == ONE) {
		const QRectF b = buttonAt(at);
		const bool over = other->underMouse();
		p.setPen(Qt::NoPen);
		p.setBrush(with(fg, over ? 36 : on ? 26 : 13));
		p.drawRoundedRect(b, b.height() / 2, b.height() / 2);
		if (other->hasFocus()) {
			p.setPen(QPen(with(brandRgb, 210), 2));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(b.adjusted(-2, -2, 2, 2), b.height() / 2 + 2, b.height() / 2 + 2);
		}
		const QColor ink = with(fg, over || on ? 245 : 178);
		const QString emoji = flags.value(lang);
		flag(emoji.isEmpty() ? QStringLiteral("🌐") : emoji, b.left() + at.button.flag, UNDER_Y * s + grown / 2, at.button.px);
		say(wordsFont(0.96, QFont::Medium), ink, languageName(), b.left() + at.button.name, UNDER_Y * s + grown / 2,
		    b.width() - at.button.name - at.button.after);
		// The arrow: another one can be picked.
		const QPointF c(b.right() - at.button.after / 2 - 1 * s, b.center().y());
		p.setPen(QPen(with(fg, 130), 1.5 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(Qt::NoBrush);
		p.drawPolyline(QPolygonF{c + QPointF(-3.5 * s, -1.8 * s), c + QPointF(0, 1.8 * s), c + QPointF(3.5 * s, -1.8 * s)});
	} else {
		// Chosen, it listens first: three bars, in the colour of a wait, and
		// why. Else what it is for.
		const bool wait = on && waiting;
		p.setPen(Qt::NoPen);
		const QPointF bars = barsAt(at).center();
		for (int i = 0; wait && i < 3; i++) {
			const qreal up = rising.isActive() ? bar_at(i, risen.elapsed()) : 1;
			const qreal w = BAR_W * s, h = BAR_H[i] * s, high = h * (0.15 + 0.85 * up);
			p.setBrush(with(QColor(t.warn), qRound(255 * qMin(1.0, 0.3 + 0.7 * up))));
			p.drawRoundedRect(QRectF(bars.x() + ((i - 1) * (BAR_W + BAR_GAP) - BAR_W / 2) * s, bars.y() + h / 2 - high, w, high), w / 2, qMin(w, high) / 2);
		}
		const QString waits = wait ? tr("Needs a moment to start") : tr("Multiple Languages");
		const QFont f = waitFont(waits, room);
		// Its lines of a length: no wider than as many lines ask.
		const int lines = lines_of(f, waits, room);
		qreal least = 0, most = room;
		while (lines > 1 && most - least > 1) {
			const qreal width = (least + most) / 2;
			(lines_of(f, waits, width) > lines || wrapped(f, waits, width).width() > width ? least : most) = width;
		}
		p.setFont(f);
		p.setPen(wait ? QColor(t.warn) : with(fg, 178));
		// Line by line: right to left, Qt would start all but the last a
		// space away from the edge.
		const qreal high = QFontMetricsF(f).lineSpacing();
		qreal y = half.top() + UNDER_Y * s - high / 2;
		QTextLayout layout(waits, f);
		layout.beginLayout();
		for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine(), y += high) {
			line.setLineWidth(most);
			mirror.text(QRectF(text, y, room, high), Qt::AlignVCenter | Qt::TextDontClip, waits.mid(line.textStart(), line.textLength()).trimmed());
		}
		layout.endLayout();
	}

	// Three lines of what is said: one language throughout, or each its own.
	const QStringList each = which == ANY ? flagsShown() : QStringList();
	const QString more = which == ANY ? moreText() : QString();
	auto word = [&](qreal x, qreal y, qreal width) {
		p.setPen(Qt::NoPen);
		p.setBrush(on ? brand : with(fg, 102));
		p.drawRoundedRect(QRectF(x, half.top() + y - 2.5 * s, width, 5 * s), 2.5 * s, 2.5 * s);
	};
	for (int i = 0; i < 3; i++) {
		const qreal y = LINE_Y[i] * s + grown;
		if (i < each.size())
			flag(each[i], mid, y, 17 * s);
		if (i == 2 && !more.isEmpty()) {
			const QFont f = wordsFont(0.89, QFont::Medium);
			const qreal says = QFontMetricsF(f).horizontalAdvance(more), gap = 8 * s;
			const qreal line = qBound(SHORT_LINE / 2 * s, room - gap - says, SHORT_LINE * s);
			word(text, y, line);
			say(f, on ? brand : with(fg, 178), more, text + line + gap, y, room - line - gap);
			continue;
		}
		const qreal gap = 4 * s, whole = qMin(room, LINE_MOST * s) * LINE_TO[i];
		int parts = 0;
		for (int n : LINE_WORDS[i])
			parts += n;
		const qreal unit = (whole - gap * (LINE_WORDS[i].size() - 1)) / parts;
		qreal x = text;
		for (int n : LINE_WORDS[i]) {
			word(x, y, n * unit);
			x += n * unit + gap;
		}
	}
}

} // namespace ui
