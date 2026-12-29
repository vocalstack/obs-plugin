#include "ui.hpp"

#include "balance.hpp"
#include "mirror.hpp"
#include "translator.hpp"

#include <QLocale>
#include <QMenu>
#include <QtMath>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QToolTip>
#include <QWheelEvent>

#include <QEnterEvent>

#include <QAbstractButton>
#include <QAccessible>
#include <QAccessibleWidget>
#include <QButtonGroup>
#include <QVariantAnimation>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QTextBoundaryFinder>
#include <QTextDocumentFragment>
#include <QAbstractItemView>
#include <QComboBox>
#include <QLabel>
#include <QFrame>
#include <QGuiApplication>
#include <QIcon>
#include <QScrollBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace ui {

const QStringList SPINNER{"⠋", "⠙", "⠹", "⠸", "⠼", "⠴", "⠦", "⠧", "⠇", "⠏"};

namespace {

// A heading or a name starts where its column starts, whichever way its
// words run. Left alone, Qt sets Arabic and Hebrew words at the right of
// their label: in an OBS laid out left to right, a heading as wide as the
// card would then stand on the right and one as wide as its words on the left.
void startWithColumn(QLabel *label)
{
	const Qt::Alignment side = label->layoutDirection() == Qt::RightToLeft ? Qt::AlignRight : Qt::AlignLeft;
	label->setAlignment((label->alignment() & Qt::AlignVertical_Mask) | side | Qt::AlignAbsolute);
}

// Words that wrap, in a language written right to left: Qt sets every line
// but the last a space's width to the left of where it belongs (the space
// the line broke at is counted twice), which shaves the first letter of a
// full line. That much room is kept clear at the label's left.
void roomForWrappedLines(QLabel *label)
{
	if (reads_right_to_left())
		label->setContentsMargins(label->fontMetrics().horizontalAdvance(QLatin1Char(' ')) + 1, 0, 0, 0);
}

// A child's place in a row `width` wide that is laid out by hand: as given
// left to right, mirrored where the interface runs right to left.
void put(QWidget *child, const QWidget *row, int width, int x, int y, int w, int h)
{
	child->setGeometry(row->layoutDirection() == Qt::RightToLeft ? width - x - w : x, y, w, h);
}

}

Theme Theme::of(const QWidget *w)
{
	Theme t;
	t.dark = w->palette().window().color().lightness() < 128;
	if (t.dark) {
		t.brand = "#55abe5";
		t.brandRgb = "85,171,229";
		t.muted = "#848eae";
		t.warn = "#f0b429";
		t.warnRgb = "240,180,41";
		t.error = "#e8695e";
		t.errorRgb = "232,105,94";
		t.live = "#f78472";
		t.liveRgb = "247,132,114";
		t.ok = "#34d399";
		t.fgRgb = "255,255,255";
	} else {
		t.brand = "#2968a3";
		t.brandRgb = "41,104,163";
		t.muted = "#65729a";
		t.warn = "#8a5a00";
		t.warnRgb = "138,90,0";
		t.error = "#b92913";
		t.errorRgb = "185,41,19";
		t.live = "#b92913";
		t.liveRgb = "185,41,19";
		t.ok = "#047857";
		t.fgRgb = "0,0,0";
	}
	// One "selected" blue for Start and the chosen pill: white on it is
	// about 6:1.
	t.primary = "#2968a3";
	t.primaryHover = "#2f75b5";
	t.primaryText = "#ffffff";
	// rgba(FGRGB,13) over the window, as one colour: a popup has nothing
	// under it to show through.
	const QColor win = w->palette().window().color();
	const float ink = t.dark ? 1.0f : 0.0f, a = 13 / 255.0f;
	t.popup = QColor::fromRgbF(win.redF() * (1 - a) + ink * a, win.greenF() * (1 - a) + ink * a,
				   win.blueF() * (1 - a) + ink * a)
			  .name();
	return t;
}

QString Theme::stylesheet() const
{
	// Alphas are 0–255: 10 ≈ 4 %, 18 ≈ 7 %, 26 ≈ 10 %, 31 ≈ 12 %, 56 ≈ 22 %.
	QString s = R"(
QLabel[role="eyebrow"] { color: rgba(FGRGB,150); }
QLabel[role="eyebrow"][level="live"] { color: LIVE; }
QLabel[role="eyebrow"][level="warn"] { color: WARN; }
QLabel[role="eyebrow"][level="error"] { color: ERROR; }
QLabel[role="muted"] { color: MUTED; }
QLabel[level="warn"] { color: WARN; }
QLabel[level="error"] { color: ERROR; }
QLabel[role="dot"][level="live"] { color: LIVE; }
QLabel[role="dot"][level="warn"] { color: WARN; }
QLabel[role="dot"][level="error"] { color: ERROR; }
QLabel[role="dot"][level="dim"] { color: rgba(LIVERGB,110); }

QPushButton[role="primary"] {
	background: PRIMARY; color: PRIMARYTEXT; border: 2px solid PRIMARY; border-radius: CTRL_Rpx; margin: 0;
	font-weight: 600; height: CTRL_B2px; min-height: CTRL_B2px; max-height: CTRL_B2px; padding: 0 14px;
}
QPushButton[role="primary"]:hover { background: PRIMARYHOVER; border-color: PRIMARYHOVER; }
QPushButton[role="primary"]:pressed { background: #1f5280; border-color: #1f5280; }
QPushButton[role="primary"]:focus { border-color: rgba(BRANDRGB,210); }
QPushButton[role="primary"]:disabled { background: rgba(FGRGB,18); border-color: transparent; color: MUTED; }
QPushButton[role="danger"] {
	background: rgba(LIVERGB,56); color: LIVE; border: 2px solid rgba(LIVERGB,140);
	border-radius: CTRL_Rpx; font-weight: 600; margin: 0;
	height: CTRL_B2px; min-height: CTRL_B2px; max-height: CTRL_B2px; padding: 0 14px;
}
QPushButton[role="danger"]:hover { background: rgba(LIVERGB,82); }
QPushButton[role="danger"]:pressed { background: rgba(LIVERGB,110); }
QPushButton[role="danger"]:focus { border-color: LIVE; }
QPushButton[role="danger"]:disabled { color: MUTED; border-color: rgba(FGRGB,26); background: rgba(FGRGB,10); }
QPushButton[role="danger"][busy="true"]:disabled { background: rgba(LIVERGB,40); color: LIVE; border-color: rgba(LIVERGB,100); }
QPushButton[role="secondary"], QPushButton[role="edit"] {
	background: rgba(FGRGB,13); border: 1px solid rgba(FGRGB,26); padding: 0 12px; margin: 0;
	height: CTRL_B1px; min-height: CTRL_B1px; max-height: CTRL_B1px; border-radius: CTRL_Rpx;
}
QPushButton[role="secondary"]:hover, QPushButton[role="edit"]:hover { background: rgba(FGRGB,26); border-color: rgba(FGRGB,40); }
QPushButton[role="secondary"]:pressed, QPushButton[role="edit"]:pressed { background: rgba(FGRGB,36); }
QPushButton[role="secondary"]:focus, QPushButton[role="edit"]:focus { border-color: rgba(BRANDRGB,210); }
QPushButton[role="secondary"]:disabled, QPushButton[role="edit"]:disabled {
	color: MUTED; background: rgba(FGRGB,10); border-color: rgba(FGRGB,18);
}
QPushButton[role="edit"] { padding: 0; min-width: CTRL_B1px; max-width: CTRL_B1px; }

QToolButton[role="link"] {
	color: BRAND; background: transparent; border: 1px solid transparent; border-radius: 4px;
	/* The whole height is the words': letters that hang below the line or stand high (Kannada, Vietnamese) are cut at the padding. */
	padding: 0 4px; margin: 0; height: 22px; min-height: 22px; max-height: 22px;
}
QToolButton[role="link"]:hover { color: PRIMARYHOVERTEXT; background: rgba(FGRGB,13); }
QToolButton[role="link"]:pressed { background: rgba(FGRGB,20); }
QToolButton[role="link"]:focus { border-color: rgba(BRANDRGB,160); }
QToolButton[role="link"]:disabled { color: MUTED; }
QToolButton[role="link"][tone="muted"] { color: MUTED; }
QToolButton[role="link"][tone="muted"]:hover { color: BRAND; }
/* A row that is off, or a link there is not yet: there, and not to be used. */
ui--OptionsLine QToolButton[role="link"]:disabled, ui--OptionsLine QToolButton[role="link"][tone="muted"]:disabled {
	color: rgba(FGRGB,80);
}
QToolButton[role="close"] { color: MUTED; background: transparent; border: none; border-radius: 4px; }
QToolButton[role="close"]:hover { color: palette(text); background: rgba(FGRGB,20); }
QToolButton[role="dismiss"] {
	color: palette(text); background: rgba(FGRGB,18); border: 1px solid rgba(FGRGB,34); border-radius: 13px;
	font-size: 13px; font-weight: 600; padding: 0;
}
QToolButton[role="dismiss"]:hover { background: rgba(FGRGB,34); border-color: rgba(FGRGB,60); }
QToolButton[role="dismiss"]:pressed { background: rgba(FGRGB,46); }
QToolButton[role="dismiss"]:focus { border-color: rgba(BRANDRGB,210); }
QToolButton[role="toggle"] {
	color: MUTED; background: transparent; border: 1px solid rgba(FGRGB,40); border-radius: 4px;
	padding: 1px 6px; font-weight: 600;
}
QToolButton[role="toggle"]:checked { background: PRIMARY; border-color: PRIMARY; color: #ffffff; }
QToolButton[role="toggle"]:focus { border-color: rgba(BRANDRGB,210); }
QToolButton[role="social"] {
	background: rgba(FGRGB,15); border: none; border-radius: 12px; padding: 2px; margin: 0;
	height: 40px; min-height: 40px; max-height: 40px;
}
QToolButton[role="social"]:hover { background: rgba(FGRGB,26); }
QToolButton[role="social"]:pressed { background: rgba(FGRGB,31); }
QToolButton[role="social"]:focus { border: 2px solid rgba(BRANDRGB,210); padding: 0; }
QToolButton[role="social"]:disabled { background: rgba(FGRGB,8); }
QToolButton[role="social"][busy="true"] { background: rgba(BRANDRGB,40); }

QFrame[role="scriptrow"] { background: rgba(FGRGB,8); border: 2px solid rgba(FGRGB,18); border-radius: 10px; }
QFrame[role="scriptrow"]:hover { background: rgba(FGRGB,14); }
QFrame[role="scriptrow"][selected="true"] { border-color: BRAND; background: rgba(BRANDRGB,22); }
QFrame[role="scriptrow"]:focus { border-color: rgba(BRANDRGB,210); }
QLabel[role="badge"] { border: 2px solid BRAND; border-radius: 8px; color: palette(text); background: transparent; }
QLabel[role="scripttag"] { color: BRAND; }
QLabel[role="chip"] { color: BRAND; background: rgba(BRANDRGB,31); border-radius: 8px; padding: 1px 7px; font-size: 10px; font-weight: 600; }
QLabel[role="chip"][tone="mute"] { color: MUTED; background: rgba(FGRGB,18); }
QLabel[role="chip"][tone="warn"] { color: WARN; background: rgba(WARNRGB,36); }
QFrame[role="ticketrow"] { border: 1px solid transparent; border-radius: 8px; }
QFrame[role="ticketrow"]:hover { background: rgba(FGRGB,13); }
QFrame[role="ticketrow"]:focus { border-color: rgba(BRANDRGB,210); }
QFrame[role="message"] { background: rgba(FGRGB,10); border: 1px solid rgba(FGRGB,18); border-radius: 10px; }
QFrame[role="message"][staff="true"] { background: rgba(BRANDRGB,28); border-color: rgba(BRANDRGB,60); }
QFrame[role="card"] { background: rgba(FGRGB,10); border: 1px solid rgba(FGRGB,18); border-radius: 10px; }
QFrame[role="rule"] { background: rgba(FGRGB,18); border: none; min-height: 1px; max-height: 1px; }
QFrame[role="callout"] { border: none; border-radius: 6px; background: rgba(BRANDRGB,31); }
QFrame[role="callout"][tone="warn"] { background: rgba(WARNRGB,31); }
QFrame[role="callout"][tone="error"] { background: rgba(ERRORRGB,31); }

/* The start panel (start-panel.cpp): the words in its well, and Stop. Waiting is said
   calmly (regular weight); running, in its tone. */
QLabel[role="pilltitle"] { color: palette(text); font-weight: 600; }
QLabel[role="pilltitle"][tone="brand"] { font-weight: 400; }
QLabel[role="pilltitle"][tone="live"] { color: LIVE; font-weight: 700; letter-spacing: PILL_SPACEpx; }
QLabel[role="pilltitle"][tone="warn"] { color: WARN; }
QLabel[role="muted"][tone="error"] { color: ERROR; }
QLabel[role="pilltitle"][tone="error"] { color: ERROR; font-weight: 700; letter-spacing: PILL_SPACEpx; }
QLabel[role="pilltitle"][tone="neutral"] { color: MUTED; font-weight: 400; }
/* A warning's colour over the running row: the colour alone, after the tones, whose
   weight and spacing stay. */
QLabel[role="pilltitle"][tint="warn"] { color: WARN; }
QLabel[role="pilltitle"][tint="error"] { color: ERROR; }
QLabel[role="pillclock"] { color: palette(text); font-weight: 600; }
QPushButton[role="pillstop"] {
	border-radius: PILLBTN_Rpx; padding: 0 12px; margin: 0; font-weight: 600;
	height: PILLBTN_Hpx; min-height: PILLBTN_Hpx; max-height: PILLBTN_Hpx;
}
QPushButton[role="pillstop"] { color: STOPTEXT; background: LIVE; border: 1px solid LIVE; }
QPushButton[role="pillstop"]:hover { background: STOPHOVER; border-color: STOPHOVER; }
QPushButton[role="pillstop"]:pressed { background: rgba(LIVERGB,190); }
QPushButton[role="pillstop"]:focus { border: 2px solid palette(text); }
QPushButton[role="pillstop"]:disabled { color: MUTED; background: rgba(FGRGB,13); border-color: rgba(FGRGB,26); }

QFrame[role="segmented"] { background: rgba(FGRGB,13); border: 1px solid rgba(FGRGB,26); border-radius: 16px; }
QFrame[role="segmented"] QPushButton {
	border: 2px solid transparent; border-radius: 13px; padding: 0 12px; background: transparent;
}
QFrame[role="segmented"][dense="true"] QPushButton { padding: 0 6px; }
QFrame[role="segmented"] QPushButton:hover { background: rgba(FGRGB,13); }
QFrame[role="segmented"] QPushButton:pressed { background: rgba(FGRGB,20); }
QFrame[role="segmented"] QPushButton:focus { border-color: rgba(BRANDRGB,210); }
QFrame[role="segmented"] QPushButton:checked { background: SEGON; color: SEGONTEXT; font-weight: 600; }
QFrame[role="segmented"] QPushButton:disabled { color: MUTED; }
QFrame[role="segmented"] QPushButton:checked:disabled { background: rgba(BRANDRGB,70); color: rgba(255,255,255,200); }

QComboBox, QLineEdit, QPlainTextEdit {
	background: rgba(FGRGB,13); border: 1px solid rgba(FGRGB,26);
}
QComboBox, QLineEdit { border-radius: CTRL_Rpx; margin: 0; }
QLineEdit { height: CTRL_B1px; min-height: CTRL_B1px; max-height: CTRL_B1px; padding: 0 12px; }
QPlainTextEdit { border-radius: 10px; padding: 4px 8px; }
/* CONTROL_H high, as Segmented. Qt also insets the open list by the 2 px
   above and below, so they keep its height right. */
QComboBox { height: CTRL_COMBOpx; min-height: CTRL_COMBOpx; max-height: CTRL_COMBOpx; padding: COMBO_PAD; }
/* The chips size themselves (LanguageChip::sizeHint, or as tall as the
   switch beside them). Qt sets a widget's minimum and maximum height from
   the larger and smaller of height and min-/max-height, so the list's
   height above would pin them too: -1 is Qt's "not set". */
ui--LanguageChip {
	margin: 0; padding: 0; border: none; background: transparent;
	height: -1px; min-height: 0; max-height: 16777215px;
}
QComboBox:hover, QLineEdit:hover, QPlainTextEdit:hover { border-color: rgba(FGRGB,40); }
QComboBox:focus, QComboBox:on, QLineEdit:focus, QPlainTextEdit:focus { border-color: rgba(BRANDRGB,210); }
QComboBox:on { border-radius: CTRL_Rpx; }
QComboBox:disabled, QLineEdit:disabled, QPlainTextEdit:disabled {
	color: MUTED; background: rgba(FGRGB,10); border-color: rgba(FGRGB,18);
}
/* Drawn by itself, greyed out too: a list's background here would also be
   taken for the page's, and the chip drawn for a light one. */
ui--LanguageChip:disabled { background: transparent; border: none; }
QComboBox::drop-down {
	subcontrol-origin: padding; subcontrol-position: center right; width: 32px;
	border: none; border-radius: 0; background: transparent;
}
QComboBox::down-arrow {
	subcontrol-origin: content; subcontrol-position: center; image: url(CHEVRONON); width: 12px; height: 7px;
}
QComboBox::down-arrow:disabled { image: url(CHEVRONOFF); }
QComboBox QLineEdit, QComboBox QLineEdit:hover, QComboBox QLineEdit:focus, QComboBox QLineEdit:disabled {
	background: transparent; border: none; border-radius: 0; padding: 0;
	height: CTRL_COMBOpx; min-height: CTRL_COMBOpx; max-height: CTRL_COMBOpx;
}
QComboBoxPrivateContainer { background: transparent; border: none; }
QComboBox QAbstractItemView {
	background: POPUPBG; border: 1px solid rgba(FGRGB,26); border-radius: 16px; padding: 0; outline: 0;
	selection-background-color: SEGON; selection-color: SEGONTEXT;
}
QComboBox QAbstractItemView::item {
	background: transparent; border: none; border-radius: 13px; min-height: 26px; margin: 1px 2px; padding: 0 12px;
}
QComboBox QAbstractItemView::item:selected { background: SEGON; color: SEGONTEXT; }
QComboBox QAbstractItemView::item:disabled { color: MUTED; }

QComboBox[level="error"] { color: ERROR; }
QLineEdit[invalid="true"], QComboBox[invalid="true"] { border: 1px solid ERROR; border-radius: CTRL_Rpx; }
QScrollArea[role="page"], QScrollArea[role="page"] > QWidget > QWidget { background: transparent; }
QWidget[role="subpanel"] { background: rgba(FGRGB,9); border: 1px solid rgba(FGRGB,16); border-radius: 16px; }
QFrame[role="section"] { background: rgba(FGRGB,6); border: 1px solid rgba(FGRGB,16); border-radius: 16px; }
)";
	s.replace("CHEVRONON", dark ? ":/vocalstack/chevron-dark.svg" : ":/vocalstack/chevron-light.svg")
		.replace("CHEVRONOFF", dark ? ":/vocalstack/chevron-dark-off.svg" : ":/vocalstack/chevron-light-off.svg")
		.replace("POPUPBG", popup);
	// CONTROL_H: as content heights inside a 1 px border, a 2 px one, and a
	// list's (1 px border, 2 px padding); a pill's radius, half of it.
	// A list's words keep clear of its edge on the side away from its arrow,
	// which Qt puts on the left where the interface runs right to left.
	s.replace("COMBO_PAD", QGuiApplication::layoutDirection() == Qt::RightToLeft ? "2px 12px 2px 0" : "2px 0 2px 12px");
	// No space between the letters of a script that joins them.
	s.replace("PILL_SPACE", letters_join() ? "0" : "1");
	s.replace("CTRL_COMBO", QString::number(CONTROL_H - 6))
		.replace("CTRL_B1", QString::number(CONTROL_H - 2))
		.replace("CTRL_B2", QString::number(CONTROL_H - 4))
		.replace("CTRL_R", QString::number(CONTROL_H / 2));
	// Stop in the panel's well: CONTROL_H less 6 px above and below.
	s.replace("PILLBTN_H", QString::number(CONTROL_H - 12 - 2)).replace("PILLBTN_R", QString::number((CONTROL_H - 12) / 2));
	s.replace("STOPTEXT", dark ? "#2a0f0a" : "#ffffff").replace("STOPHOVER", dark ? "#f99a8b" : "#a32411");
	s.replace("SEGONTEXT", dark ? "#13142b" : "#ffffff");
	s.replace("SEGON", dark ? "#6aaee6" : primary);
	s.replace("PRIMARYHOVERTEXT", dark ? "#85b4e0" : "#1f4e7a")
		.replace("PRIMARYHOVER", primaryHover)
		.replace("PRIMARYTEXT", primaryText)
		.replace("PRIMARY", primary)
		.replace("BRANDRGB", brandRgb)
		.replace("BRAND", brand)
		.replace("MUTED", muted)
		.replace("WARNRGB", warnRgb)
		.replace("WARN", warn)
		.replace("ERRORRGB", errorRgb)
		.replace("ERROR", error)
		.replace("LIVERGB", liveRgb)
		.replace("LIVE", live)
		.replace("FGRGB", fgRgb);
	return s;
}

int wordsWidth(const QAbstractButton *button, const QString &words)
{
	// As QPushButton and QToolButton size their own text.
	return button->fontMetrics().size(Qt::TextShowMnemonic, words).width();
}

int chromeWidth(const QAbstractButton *button)
{
	return button->sizeHint().width() - wordsWidth(button, button->text());
}

void scaleFont(QFont &font, qreal by)
{
	if (font.pointSizeF() > 0)
		font.setPointSizeF(font.pointSizeF() * by);
	else if (font.pixelSize() > 0)
		font.setPixelSize(qMax(1, qRound(font.pixelSize() * by)));
}

void repolish(QWidget *w)
{
	w->style()->unpolish(w);
	w->style()->polish(w);
	w->update();
}

void setRole(QWidget *w, const char *role)
{
	w->setProperty("role", role);
	repolish(w);
}

InfoButton::InfoButton(const QString &name, QWidget *parent) : QAbstractButton(parent)
{
	setCursor(Qt::PointingHandCursor);
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	setFocusPolicy(Qt::TabFocus);
	setAttribute(Qt::WA_Hover);
	setAccessibleName(name);
	setToolTip(tr("How it works"));
}

QSize InfoButton::sizeHint() const
{
	return QSize(16, 16);
}

void InfoButton::enterEvent(QEnterEvent *event)
{
	hovered = true;
	update();
	QAbstractButton::enterEvent(event);
}

void InfoButton::leaveEvent(QEvent *event)
{
	hovered = false;
	update();
	QAbstractButton::leaveEvent(event);
}

void InfoButton::paintEvent(QPaintEvent *)
{
	const Theme t = Theme::of(this);
	const QStringList rgb = t.fgRgb.split(',');
	QColor ink(rgb.value(0).toInt(), rgb.value(1).toInt(), rgb.value(2).toInt(), hovered || hasFocus() ? 220 : 140);
	if (hasFocus())
		ink = QColor(t.brand);
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
	p.setPen(QPen(ink, 1.3));
	p.setBrush(Qt::NoBrush);
	p.drawEllipse(r);
	// The i: a dot and a stem.
	p.setPen(Qt::NoPen);
	p.setBrush(ink);
	const qreal cx = r.center().x();
	p.drawEllipse(QPointF(cx, r.top() + r.height() * 0.28), 1.1, 1.1);
	p.drawRoundedRect(QRectF(cx - 0.75, r.top() + r.height() * 0.42, 1.5, r.height() * 0.36), 0.75, 0.75);
}

namespace {

// Words over the page beside what they are about, until a click elsewhere or
// Esc.
class NoteBubble : public QFrame {
public:
	NoteBubble(QWidget *of, const QString &html, const std::function<void(const QString &)> &followed) : QFrame(of, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
	{
		// The page's colours: a frame with a see-through tint has that
		// tint (white, on a dark page) for its own.
		const QWidget *page = of;
		while (page->parentWidget() && page->palette().window().color().alpha() < 255)
			page = page->parentWidget();
		const Theme t = Theme::of(page);
		fill = QColor(t.popup);
		const QStringList rgb = t.fgRgb.split(',');
		edge = QColor(rgb.value(0).toInt(), rgb.value(1).toInt(), rgb.value(2).toInt(), 40);
		setAttribute(Qt::WA_TranslucentBackground);
		setAttribute(Qt::WA_DeleteOnClose);
		auto *v = new QVBoxLayout(this);
		v->setContentsMargins(14, 11, 14, 12);
		auto *words = new QLabel(html);
		words->setTextFormat(Qt::RichText);
		words->setWordWrap(true);
		words->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
		// No wider than the dock's own page would have it.
		words->setFixedWidth(qBound(160, of->window()->width() - 60, 260));
		connect(words, &QLabel::linkActivated, this, [this, followed](const QString &link) {
			close();
			if (followed)
				followed(link);
		});
		v->addWidget(words);
		adjustSize();
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(QPen(edge, 1));
		p.setBrush(fill);
		p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12, 12);
	}

private:
	QColor fill, edge;
};

} // namespace

QWidget *say_beside(QWidget *of, const QRect &beside, const QString &html, const std::function<void(const QString &)> &followed)
{
	auto *bubble = new NoteBubble(of, html, followed);
	// Under it, its end at the thing's own, inside the screen.
	const QSize size = bubble->size();
	const QRect at(of->mapToGlobal(beside.topLeft()), beside.size());
	int x = of->layoutDirection() == Qt::RightToLeft ? at.left() - 4 : at.right() + 5 - size.width();
	int y = at.bottom() + 6;
	if (const QScreen *on = of->screen()) {
		const QRect room = on->availableGeometry();
		x = qBound(room.left() + 4, x, qMax(room.left() + 4, room.right() - 4 - size.width()));
		if (y + size.height() > room.bottom())
			y = at.top() - 6 - size.height();
	}
	bubble->move(x, y);
	bubble->show();
	return bubble;
}

NoteMark::NoteMark(QWidget *parent) : QAbstractButton(parent)
{
	setCursor(Qt::PointingHandCursor);
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	setFocusPolicy(Qt::TabFocus);
	setAttribute(Qt::WA_Hover);
	connect(this, &QAbstractButton::clicked, this, &NoteMark::say);
	hide();
}

QSize NoteMark::sizeHint() const
{
	return QSize(18, 18);
}

void NoteMark::setNote(const QString &html, bool warn)
{
	if (html == note && warn == warning)
		return;
	note = html;
	warning = warn;
	setToolTip(note);
	setAccessibleName(QTextDocumentFragment::fromHtml(note).toPlainText());
	if (bubble)
		bubble->close(); // it says what no longer holds
	setVisible(!note.isEmpty());
	update();
}

void NoteMark::say()
{
	if (note.isEmpty() || !isVisible() || (bubble && bubble->isVisible()))
		return;
	bubble = say_beside(this, rect(), note, [this](const QString &link) { emit linkActivated(link); });
}

void NoteMark::hideEvent(QHideEvent *event)
{
	if (bubble)
		bubble->close();
	QAbstractButton::hideEvent(event);
}

void NoteMark::enterEvent(QEnterEvent *event)
{
	hovered = true;
	update();
	QAbstractButton::enterEvent(event);
}

void NoteMark::leaveEvent(QEvent *event)
{
	hovered = false;
	update();
	QAbstractButton::leaveEvent(event);
}

void NoteMark::paintEvent(QPaintEvent *)
{
	const Theme t = Theme::of(this);
	const QStringList rgb = t.fgRgb.split(',');
	QColor ink(rgb.value(0).toInt(), rgb.value(1).toInt(), rgb.value(2).toInt(), hovered ? 220 : 140);
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF r = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
	const qreal cx = r.center().x();
	// A dot and a stem: the i's dot on top, the exclamation mark's under.
	auto sign = [&](const QColor &col, qreal dot, qreal stem) {
		p.setPen(Qt::NoPen);
		p.setBrush(col);
		p.drawEllipse(QPointF(cx, r.top() + r.height() * dot), 1.15, 1.15);
		p.drawRoundedRect(QRectF(cx - 0.85, r.top() + r.height() * stem, 1.7, r.height() * 0.36), 0.85, 0.85);
	};
	if (warning) {
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(t.warn));
		p.drawEllipse(r);
		sign(QColor(t.warn).lightnessF() > 0.45 ? QColor(0x1d, 0x1f, 0x26) : QColor(Qt::white), 0.74, 0.22);
	} else {
		p.setPen(QPen(hasFocus() ? QColor(t.brand) : ink, 1.3));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(r);
		sign(hasFocus() ? QColor(t.brand) : ink, 0.28, 0.42);
	}
	if (warning && (hasFocus() || hovered)) {
		p.setPen(QPen(hasFocus() ? QColor(t.brand) : ink, 1.5));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(r.adjusted(-0.7, -0.7, 0.7, 0.7));
	}
}

// A small upper-case label's type, from the page's.
static QFont eyebrow_font(QFont f)
{
	scaleFont(f, 0.78);
	f.setCapitalization(QFont::AllUppercase);
	f.setLetterSpacing(QFont::AbsoluteSpacing, letter_space(0.8));
	f.setWeight(QFont::Medium);
	return f;
}

void hugName(QLabel *name)
{
	// Its typeface is the page's once it shows, and OBS's font size may change.
	class Hug : public QObject {
	public:
		explicit Hug(QLabel *l) : QObject(l), label(l) { fit(); }
		void fit() { label->setMaximumWidth(label->fontMetrics().size(0, label->text()).width() + 2); }
		bool eventFilter(QObject *, QEvent *e) override
		{
			if (e->type() == QEvent::Polish || e->type() == QEvent::FontChange || e->type() == QEvent::StyleChange || e->type() == QEvent::Show)
				fit();
			return false;
		}

	private:
		QLabel *label;
	};
	name->setWordWrap(true);
	name->installEventFilter(new Hug(name));
}

QLabel *eyebrow(const QString &text, QWidget *parent)
{
	auto *l = new QLabel(for_capitals(text), parent);
	l->setProperty("role", "eyebrow");
	l->setFont(eyebrow_font(l->font()));
	startWithColumn(l);
	return l;
}

QLabel *muted(const QString &text, QWidget *parent)
{
	auto *l = new QLabel(text, parent);
	l->setProperty("role", "muted");
	l->setWordWrap(true);
	roomForWrappedLines(l);
	return l;
}

QLabel *title(const QString &text, QWidget *parent)
{
	auto *l = new QLabel(text, parent);
	QFont f = l->font();
	scaleFont(f, 1.15);
	f.setWeight(QFont::DemiBold);
	l->setFont(f);
	l->setWordWrap(true);
	roomForWrappedLines(l);
	return l;
}

QWidget *field(QVBoxLayout *into, const QString &label, QWidget *control, QWidget *note)
{
	auto *block = new QWidget;
	auto *v = new QVBoxLayout(block);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(GAP_LABEL);
	v->addWidget(eyebrow(label));
	v->addWidget(control);
	if (note) {
		v->addSpacing(4); // 8 px under its control, which it belongs to
		v->addWidget(note);
	}
	into->addWidget(block);
	return block;
}

QFrame *rule(QWidget *parent)
{
	auto *f = new QFrame(parent);
	f->setProperty("role", "rule");
	f->setFixedHeight(1);
	return f;
}

QToolButton *linkButton(const QString &text, QWidget *parent, const char *tone)
{
	auto *b = new QToolButton(parent);
	b->setText(text);
	b->setAutoRaise(true);
	b->setCursor(Qt::PointingHandCursor);
	b->setProperty("role", "link");
	if (tone)
		b->setProperty("tone", tone);
	return b;
}

namespace {

// A combo box's rows through the stylesheet's ::item rules (Qt's own
// delegates ignore them), its separators as the page's hairline.
class FieldItemDelegate : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;

	void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		if (index.data(SectionRole).toBool()) {
			// A small heading: upper case, muted, on the rows' left edge.
			const QColor ink = option.widget ? QColor(Theme::of(option.widget).muted)
							 : option.palette.color(QPalette::PlaceholderText);
			QFont f = option.font;
			scaleFont(f, 0.85);
			f.setWeight(QFont::DemiBold);
			f.setCapitalization(QFont::AllUppercase);
			f.setLetterSpacing(QFont::AbsoluteSpacing, letter_space(0.6));
			painter->save();
			painter->setFont(f);
			painter->setPen(ink);
			painter->drawText(option.rect.adjusted(14, 0, -14, -3), Qt::AlignLeft | Qt::AlignBottom,
					  for_capitals(index.data().toString()));
			painter->restore();
			return;
		}
		if (!isSeparator(index)) {
			QStyledItemDelegate::paint(painter, option, index);
			const QVariant checked = index.data(CheckedRole);
			if (checked.isValid() && checked.toBool()) {
				// A tick at the row's right end.
				const QColor brand = option.widget ? QColor(Theme::of(option.widget).brand)
								   : option.palette.color(QPalette::Highlight);
				const bool on = option.state & QStyle::State_Selected;
				painter->save();
				painter->setRenderHint(QPainter::Antialiasing);
				QPen pen(on ? option.palette.color(QPalette::HighlightedText) : brand, 2);
				pen.setCapStyle(Qt::RoundCap);
				pen.setJoinStyle(Qt::RoundJoin);
				painter->setPen(pen);
				// At the row's end: its left where the list runs right to left.
				const QRectF r = option.rect;
				const qreal x = option.direction == Qt::RightToLeft ? r.left() + 14 : r.right() - 14 - 11,
					    cy = r.center().y() + 0.5;
				const QPointF pts[3] = {{x, cy}, {x + 3.5, cy + 3.5}, {x + 11, cy - 4}};
				painter->drawPolyline(pts, 3);
				painter->restore();
			}
			return;
		}
		QColor line = option.palette.color(QPalette::Text);
		line.setAlpha(18);
		const QRect r = option.rect;
		painter->fillRect(QRect(r.left() + 12, r.top() + r.height() / 2, qMax(0, r.width() - 24), 1), line);
	}

	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		if (isSeparator(index))
			return QSize(0, 2 * GAP_LABEL + 1);
		if (index.data(SectionRole).toBool())
			return QSize(0, option.fontMetrics.height() + 14);
		return QStyledItemDelegate::sizeHint(option, index);
	}

private:
	static bool isSeparator(const QModelIndex &index)
	{
		return index.data(Qt::AccessibleDescriptionRole).toString() == QLatin1String("separator");
	}
};

} // namespace

void polishFields(QWidget *root)
{
	for (QComboBox *combo : root->findChildren<QComboBox *>()) {
		if (combo->property("fieldPolished").toBool())
			continue;
		combo->setProperty("fieldPolished", true);
		combo->setItemDelegate(new FieldItemDelegate(combo));
		// The list's window clear, so its rounded corners show.
		QWidget *popup = combo->view()->window();
		if (popup != combo->window()) {
			popup->setWindowFlag(Qt::FramelessWindowHint);
			popup->setAttribute(Qt::WA_TranslucentBackground);
		}
	}
}

namespace {

constexpr int FLAG_PX = 18;

QIcon flag_icon(const QString &emoji, qreal dpr)
{
	QPixmap pm(QSize(FLAG_PX, FLAG_PX) * dpr);
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);
	if (!emoji.isEmpty()) {
		QPainter p(&pm);
		QFont f;
		f.setPixelSize(FLAG_PX - 3);
		p.setFont(f);
		p.drawText(QRect(0, 0, FLAG_PX, FLAG_PX), Qt::AlignCenter, emoji);
	}
	return QIcon(pm);
}

} // namespace

namespace {

// A line icon on the 24-unit grid the dashboard's are drawn on, with the
// painter's pen.
void draw_line_icon(QPainter &p, const QString &kind)
{
	if (kind == QLatin1String("add")) {
		p.drawLine(QPointF(12, 5), QPointF(12, 19));
		p.drawLine(QPointF(5, 12), QPointF(19, 12));
	} else if (kind == QLatin1String("gear")) {
		// Eight square-cut teeth round a ring, and the hole.
		const QPointF c(12, 12);
		auto at = [c](qreal r, qreal deg) {
			const qreal a = qDegreesToRadians(deg);
			return QPointF(c.x() + r * qCos(a), c.y() + r * qSin(a));
		};
		const qreal outer = 9.6, inner = 7.0;
		QPainterPath gear;
		for (int i = 0; i < 8; i++) {
			const qreal a = i * 45.0;
			if (i == 0)
				gear.moveTo(at(inner, a - 13));
			else
				gear.lineTo(at(inner, a - 13));
			gear.lineTo(at(outer, a - 8));
			gear.lineTo(at(outer, a + 8));
			gear.lineTo(at(inner, a + 13));
			gear.lineTo(at(inner, a + 22.5));
		}
		gear.closeSubpath();
		p.drawPath(gear);
		p.drawEllipse(c, 3.0, 3.0);
	} else if (kind == QLatin1String("switch")) {
		// Two arrows passing: one way along the top, back along the
		// bottom.
		p.drawLine(QPointF(5, 8), QPointF(19, 8));
		const QPointF right[3] = {{15, 4}, {19, 8}, {15, 12}};
		p.drawPolyline(right, 3);
		p.drawLine(QPointF(19, 16), QPointF(5, 16));
		const QPointF left[3] = {{9, 12}, {5, 16}, {9, 20}};
		p.drawPolyline(left, 3);
	} else if (kind == QLatin1String("open")) {
		// A box opened at its corner, an arrow leaving it.
		const QPointF box[5] = {{11, 5}, {5, 5}, {5, 19}, {19, 19}, {19, 13}};
		p.drawPolyline(box, 5);
		const QPointF head[3] = {{14, 5}, {19, 5}, {19, 10}};
		p.drawPolyline(head, 3);
		p.drawLine(QPointF(19, 5), QPointF(11, 13));
	} else if (kind == QLatin1String("retry")) {
		// Once round, and an arrow where it comes back to the top.
		p.drawArc(QRectF(5, 5, 14, 14), 35 * 16, 290 * 16);
		const QPointF head[3] = {{18.6, 3.8}, {18.6, 8.2}, {14.2, 8.2}};
		p.drawPolyline(head, 3);
	} else if (kind == QLatin1String("signout")) {
		// A door frame, an arrow going out of it.
		const QPointF door[4] = {{10, 4}, {5, 4}, {5, 20}, {10, 20}};
		p.drawPolyline(door, 4);
		p.drawLine(QPointF(10, 12), QPointF(20, 12));
		const QPointF head[3] = {{16, 8}, {20, 12}, {16, 16}};
		p.drawPolyline(head, 3);
	} else {
		// A pencil leaning right: its body, the tip, and the band under
		// the eraser.
		QPainterPath body;
		body.moveTo(16.5, 3.5);
		body.lineTo(20.5, 7.5);
		body.lineTo(8, 20);
		body.lineTo(3.5, 20.5);
		body.lineTo(4, 16);
		body.closeSubpath();
		p.drawPath(body);
		p.drawLine(QPointF(14, 6), QPointF(18, 10));
	}
}

QPen line_pen(const QColor &ink)
{
	QPen pen(ink, 1.8);
	pen.setCapStyle(Qt::RoundCap);
	pen.setJoinStyle(Qt::RoundJoin);
	return pen;
}

QColor fg_of(const Theme &t, int alpha)
{
	const QStringList rgb = t.fgRgb.split(',');
	return QColor(rgb.value(0).toInt(), rgb.value(1).toInt(), rgb.value(2).toInt(), alpha);
}

// A menu's highlighted row, as the language pickers' lists: a lighter blue with
// dark text on a dark theme, the selected blue with white on a light one.
QColor menu_on(const Theme &t)
{
	return t.dark ? QColor(0x6a, 0xae, 0xe6) : QColor(t.primary);
}

QColor menu_on_text(const Theme &t)
{
	return t.dark ? QColor(0x13, 0x14, 0x2b) : QColor(Qt::white);
}

} // namespace

QIcon lineIcon(const QString &kind, const QColor &ink, int px, qreal dpr)
{
	QPixmap pm(QSize(px, px) * dpr);
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	p.scale(px / 24.0, px / 24.0);
	p.setPen(line_pen(ink));
	p.setBrush(Qt::NoBrush);
	draw_line_icon(p, kind);
	return QIcon(pm);
}

QIcon menuIcon(const QString &kind, const QWidget *w, int px)
{
	const Theme t = Theme::of(w);
	const qreal dpr = w->devicePixelRatioF();
	QColor faint(t.muted);
	faint.setAlpha(110);
	QIcon icon;
	icon.addPixmap(lineIcon(kind, QColor(t.muted), px, dpr).pixmap(QSize(px, px), dpr), QIcon::Normal);
	const QPixmap on = lineIcon(kind, menu_on_text(t), px, dpr).pixmap(QSize(px, px), dpr);
	icon.addPixmap(on, QIcon::Active);
	icon.addPixmap(on, QIcon::Selected);
	icon.addPixmap(lineIcon(kind, faint, px, dpr).pixmap(QSize(px, px), dpr), QIcon::Disabled);
	return icon;
}

void styleMenu(QMenu *menu, const QWidget *w)
{
	const Theme t = Theme::of(w);
	menu->setWindowFlags(menu->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
	menu->setAttribute(Qt::WA_TranslucentBackground);
	menu->setToolTipsVisible(true);
	// A touch lighter than the window on a dark theme, near white on a
	// light one: the menu stands off the dock without a shadow.
	const QColor win = w->palette().window().color();
	const qreal lift = t.dark ? 0.07 : 0.7;
	const QColor panel = QColor::fromRgbF(win.redF() + (1 - win.redF()) * lift, win.greenF() + (1 - win.greenF()) * lift,
					      win.blueF() + (1 - win.blueF()) * lift);
	auto rgba = [](const QColor &c) {
		return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
	};
	menu->setStyleSheet(t.stylesheet() + QStringLiteral(R"(
QMenu { background: %1; border: 1px solid %2; border-radius: 14px; padding: 6px 4px; color: %3; }
QMenu::item { background: transparent; border-radius: 9px; margin: 1px 2px; padding: 7px 16px 7px 8px; }
QMenu::item:selected { background: %4; color: %5; }
QMenu::item:disabled { color: %6; }
QMenu::icon { padding-left: 10px; }
QMenu::separator { height: 1px; background: %7; margin: 5px 12px; }
)")
						     .arg(panel.name(), rgba(fg_of(t, t.dark ? 34 : 30)), rgba(fg_of(t, 235)),
							  menu_on(t).name(), menu_on_text(t).name(), t.muted,
							  rgba(fg_of(t, 22))));
}

void setLanguageFlags(QComboBox *box, const QHash<QString, QString> &flags, const QHash<QString, QString> &extra)
{
	const qreal dpr = box->devicePixelRatioF();
	QHash<QString, QIcon> made;
	box->setIconSize(QSize(FLAG_PX, FLAG_PX));
	const QFontMetrics fm(box->view()->font());
	int widest = 0;
	for (int i = 0; i < box->count(); i++) {
		if (box->itemData(i, Qt::AccessibleDescriptionRole).toString() == QLatin1String("separator"))
			continue;
		const QString code = box->itemData(i).toString();
		const QString emoji = flags.contains(code) ? flags.value(code) : extra.value(code);
		if (!made.contains(emoji))
			made.insert(emoji, flag_icon(emoji, dpr));
		box->setItemIcon(i, made.value(emoji));
		widest = qMax(widest, fm.horizontalAdvance(box->itemText(i)));
	}
	// Names in full: row padding (12 + 12), the flag and its gap, the
	// list's margins and its scroll bar.
	QAbstractItemView *view = box->view();
	view->setTextElideMode(Qt::ElideNone);
	const int scroll = view->verticalScrollBar() ? view->verticalScrollBar()->sizeHint().width() : 12;
	const int tick = box->property("multiSelect").toBool() ? 28 : 0;
	view->setMinimumWidth(widest + 24 + FLAG_PX + 8 + 8 + scroll + tick);
}

void tabFocusOnly(QWidget *root)
{
	for (QAbstractButton *b : root->findChildren<QAbstractButton *>())
		b->setFocusPolicy(Qt::TabFocus);
}

void flash(QAbstractButton *button, const QString &text, int ms)
{
	if (button->property("flashing").toBool())
		return;
	const QString was = button->text();
	button->setProperty("flashing", true);
	button->setText(text);
	QPointer<QAbstractButton> b(button);
	QTimer::singleShot(ms, button, [b, was]() {
		if (!b)
			return;
		b->setText(was);
		b->setProperty("flashing", false);
		// Its own words again, as it is wide now.
		if (auto *fitted = qobject_cast<FitButton *>(b.data()))
			fitted->fit();
	});
}

namespace {
// fitLink: the link's words chosen again whenever its row is another width.
class LinkFit : public QObject {
public:
	LinkFit(QToolButton *button, const QStringList &words, QWidget *row) : QObject(button), link(button), forms(words), within(row)
	{
		within->installEventFilter(this);
		fit();
	}

protected:
	bool eventFilter(QObject *, QEvent *event) override
	{
		if (event->type() == QEvent::Resize)
			fit();
		return false;
	}

private:
	void fit()
	{
		const int chrome = chromeWidth(link);
		const QMargins around = within->layout() ? within->layout()->contentsMargins() : QMargins();
		const int room = within->width() - around.left() - around.right();
		QString words = forms.last();
		for (const QString &form : forms)
			if (wordsWidth(link, form) + chrome <= room) {
				words = form;
				break;
			}
		if (link->text() != words)
			link->setText(words);
	}
	QToolButton *link;
	QStringList forms;
	QWidget *within;
};
} // namespace

void fitLink(QToolButton *link, const QStringList &forms, QWidget *within)
{
	if (forms.isEmpty())
		return;
	link->setAccessibleName(forms.first());
	link->setMinimumWidth(1);
	new LinkFit(link, forms, within);
}

Segmented::Segmented(QWidget *parent) : QFrame(parent), group(new QButtonGroup(this))
{
	setProperty("role", "segmented");
	group->setExclusive(true);
	auto *h = new QHBoxLayout(this);
	h->setContentsMargins(2, 2, 2, 2);
	h->setSpacing(0);
	connect(group, &QButtonGroup::buttonClicked, this,
		[this](QAbstractButton *b) { emit changed(b->property("value")); });
	// As wide as the field, its options sharing it equally, so every control
	// on a page ends at the same right edge.
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QSize Segmented::minimumSizeHint() const
{
	int widest = 0;
	for (QAbstractButton *b : group->buttons())
		widest = qMax(widest, b->minimumWidth());
	const QMargins around = layout()->contentsMargins() + contentsMargins();
	return QSize(widest + around.left() + around.right(), QFrame::minimumSizeHint().height());
}

void Segmented::resizeEvent(QResizeEvent *event)
{
	QFrame::resizeEvent(event);
	fit();
}

// Side by side while every option has the width its words ask, else one
// under the other. The frame is as high as its rows either way.
void Segmented::fit()
{
	auto *box = static_cast<QBoxLayout *>(layout());
	int sideBySide = 0;
	for (QAbstractButton *b : group->buttons())
		sideBySide += b->minimumWidth();
	const QMargins around = box->contentsMargins();
	const int room = contentsRect().width() - around.left() - around.right();
	const QBoxLayout::Direction way = room < sideBySide ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
	if (box->direction() != way)
		box->setDirection(way);
}

void Segmented::setDense(bool on)
{
	setProperty("dense", on);
}

void Segmented::addOption(const QString &label, const QVariant &value, const QString &tip)
{
	auto *b = new QPushButton(label, this);
	b->setToolTip(tip);
	b->setCheckable(true);
	b->setCursor(Qt::PointingHandCursor);
	b->setProperty("value", value);
	b->setFixedHeight(26); // OBS's theme and the frame make it CONTROL_H (default density)
	// As wide as its bold (selected) label, so it never clips: the words,
	// the stylesheet's padding and border, and a little to spare.
	QFont bold = b->font();
	bold.setWeight(QFont::DemiBold);
	const int around = property("dense").toBool() ? 2 * 6 + 6 : 2 * 12 + 8;
	b->setMinimumWidth(QFontMetrics(bold).horizontalAdvance(label) + around);
	b->installEventFilter(this);
	group->addButton(b);
	static_cast<QBoxLayout *>(layout())->addWidget(b, 1);
	if (group->buttons().size() == 1)
		b->setChecked(true);
	fit();
}

QVariant Segmented::value() const
{
	return group->checkedButton() ? group->checkedButton()->property("value") : QVariant();
}

void Segmented::setValue(const QVariant &value)
{
	for (QAbstractButton *b : group->buttons())
		if (b->property("value") == value) {
			b->setChecked(true);
			return;
		}
}

// A greyed button takes its clicks and says nothing: answered here, before it
// gets them.
bool Segmented::eventFilter(QObject *watched, QEvent *event)
{
	auto *b = qobject_cast<QAbstractButton *>(watched);
	if (b && !b->isEnabled() && !whyDisabled.isEmpty()) {
		if (event->type() == QEvent::ToolTip) {
			QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(), whyDisabled, b);
			return true;
		}
		if (event->type() == QEvent::MouseButtonRelease && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
			if (bubble)
				bubble->close();
			bubble = say_beside(this, b->geometry(), whyDisabled.toHtmlEscaped());
			return true;
		}
	}
	return QFrame::eventFilter(watched, event);
}

QWidget *Segmented::option(const QVariant &value) const
{
	for (QAbstractButton *b : group->buttons())
		if (b->property("value") == value)
			return b;
	return nullptr;
}

Callout::Callout(QWidget *parent) : QFrame(parent)
{
	setProperty("role", "callout");
	setProperty("tone", "info");
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(10, 6, 4, 8);
	outer->setSpacing(6);
	auto *row = new QHBoxLayout;
	row->setSpacing(4);
	text = new QLabel(this);
	text->setWordWrap(true);
	text->setTextFormat(Qt::RichText);
	text->setTextInteractionFlags(Qt::TextBrowserInteraction);
	text->setContentsMargins(0, 2, 0, 0);
	connect(text, &QLabel::linkActivated, this, &Callout::linkActivated);
	text->installEventFilter(this);
	close = new QToolButton(this);
	close->setText(QStringLiteral("✕"));
	close->setToolTip(tr("Dismiss"));
	close->setAutoRaise(true);
	close->setFixedSize(24, 24);
	close->setProperty("role", "close");
	connect(close, &QToolButton::clicked, this, &Callout::dismissed);
	row->addWidget(text, 1);
	row->addWidget(close, 0, Qt::AlignTop);
	outer->addLayout(row);
	actions = new QWidget(this);
	auto *ah = new QHBoxLayout(actions);
	ah->setContentsMargins(0, 0, 0, 0);
	ah->addStretch(1);
	actions->hide();
	outer->addWidget(actions);
}

void Callout::setTone(const char *tone)
{
	if (property("tone").toString() == QLatin1String(tone))
		return;
	setProperty("tone", tone);
	repolish(this);
}

void Callout::setText(const QString &html)
{
	balanced = false;
	text->setText(html);
}

void Callout::setBalancedText(const QString &t, const QString &b)
{
	title = t;
	body = b;
	balanced = true;
	rebalance();
}

bool Callout::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == text && balanced && (event->type() == QEvent::Resize || event->type() == QEvent::FontChange))
		rebalance();
	return QFrame::eventFilter(watched, event);
}

void Callout::rebalance()
{
	// A pixel or two to spare: rich text lays out a hair wider than the
	// font's own measure, and a line that no longer fits would wrap again.
	const int width = text->contentsRect().width() - 2;
	auto part = [width](const QString &s, const QFont &font) {
		const QFontMetrics fm(font);
		QStringList lines =
			balance_lines(s, width, [&fm](const QString &x) { return fm.horizontalAdvance(x); });
		for (QString &l : lines)
			l = l.toHtmlEscaped();
		return lines.join(QStringLiteral("<br>"));
	};
	QFont bold = text->font();
	bold.setBold(true);
	QString html;
	if (!title.isEmpty())
		html = QStringLiteral("<b>%1</b>").arg(part(title, bold));
	if (!body.isEmpty())
		html += (html.isEmpty() ? QString() : QStringLiteral("<br>")) + part(body, text->font());
	if (html != text->text())
		text->setText(html);
}

void Callout::setDismissible(bool on)
{
	close->setVisible(on);
}

void Callout::addAction(QWidget *w)
{
	auto *h = static_cast<QHBoxLayout *>(actions->layout());
	h->insertWidget(h->count() - 1, w);
	actions->show();
}

ElidedLabel::ElidedLabel(QWidget *parent) : QLabel(parent)
{
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
	setTextInteractionFlags(Qt::TextSelectableByMouse);
}

void ElidedLabel::setFullText(const QString &text)
{
	full = text;
	setToolTip(text);
	updateGeometry();
	refit();
}

QSize ElidedLabel::sizeHint() const
{
	return QSize(fontMetrics().horizontalAdvance(full) + 4, QLabel::minimumSizeHint().height());
}

QSize ElidedLabel::minimumSizeHint() const
{
	return QSize(20, QLabel::minimumSizeHint().height());
}

void ElidedLabel::resizeEvent(QResizeEvent *event)
{
	QLabel::resizeEvent(event);
	refit();
}

void ElidedLabel::refit()
{
	QLabel::setText(fontMetrics().elidedText(full, mode, qMax(0, width())));
}

Switch::Switch(QWidget *parent) : QAbstractButton(parent)
{
	setCheckable(true);
	setCursor(Qt::PointingHandCursor);
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QSize Switch::sizeHint() const
{
	// iOS's proportions (51 × 31) at about the scale of the 40 px controls.
	return QSize(48, 28);
}

void Switch::paintEvent(QPaintEvent *)
{
	const Theme t = Theme::of(this);
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	// On is at the end: the left where the interface runs right to left.
	Mirror mirror(p, this);
	const QRectF track = QRectF(rect()).adjusted(1, 1, -1, -1);
	const qreal r = track.height() / 2;
	// On: the chosen pill's blue (Segmented, a list's chosen row).
	QColor on(t.dark ? QStringLiteral("#6aaee6") : t.primary), off = palette().text().color();
	off.setAlpha(t.dark ? 60 : 50);
	if (!isEnabled()) {
		on.setAlpha(110);
		off.setAlpha(30);
	}
	p.setPen(Qt::NoPen);
	p.setBrush(isChecked() ? on : off);
	p.drawRoundedRect(track, r, r);
	if (hasFocus()) {
		QColor ring(t.brand);
		ring.setAlpha(210);
		p.setPen(QPen(ring, 2));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(track.adjusted(-0.5, -0.5, 0.5, 0.5), r, r);
		p.setPen(Qt::NoPen);
	}
	const qreal inset = 3;
	const qreal d = track.height() - 2 * inset;
	const qreal x = isChecked() ? track.right() - inset - d : track.left() + inset;
	p.setBrush(isEnabled() ? QColor(Qt::white) : QColor(255, 255, 255, 150));
	p.drawEllipse(QRectF(x, track.top() + inset, d, d));
}

namespace {

// To a screen reader a Disclosure is a button that is expanded or collapsed,
// not one that is checked.
class DisclosureAccessible : public QAccessibleWidget {
public:
	explicit DisclosureAccessible(QWidget *w) : QAccessibleWidget(w, QAccessible::Button) {}

	QAccessible::State state() const override
	{
		QAccessible::State s = QAccessibleWidget::state();
		const bool open = static_cast<QAbstractButton *>(widget())->isChecked();
		s.checkable = false;
		s.checked = false;
		s.expandable = true;
		s.expanded = open;
		s.collapsed = !open;
		return s;
	}

	QString text(QAccessible::Text t) const override
	{
		if (t == QAccessible::Name && widget()->accessibleName().isEmpty())
			return static_cast<QAbstractButton *>(widget())->text();
		return QAccessibleWidget::text(t);
	}

	QStringList actionNames() const override { return {pressAction()}; }

	void doAction(const QString &action) override
	{
		if (action == pressAction())
			static_cast<QAbstractButton *>(widget())->click();
	}
};

QAccessibleInterface *disclosureAccessible(const QString &className, QObject *object)
{
	if (className == QLatin1String("ui::Disclosure") && object && object->isWidgetType())
		return new DisclosureAccessible(static_cast<QWidget *>(object));
	return nullptr;
}

// The chevron's button: the switches' height, round.
constexpr int KNOB = 28;

} // namespace

Disclosure::Disclosure(const QString &text, QWidget *parent) : QAbstractButton(parent)
{
	static const bool registered = (QAccessible::installFactory(disclosureAccessible), true);
	(void)registered;
	setText(text);
	setCheckable(true);
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::TabFocus);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	spin = new QVariantAnimation(this);
	spin->setDuration(160);
	spin->setEasingCurve(QEasingCurve::OutCubic);
	connect(spin, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
		turn = v.toReal();
		update();
	});
	connect(this, &QAbstractButton::toggled, this, [this](bool open) {
		spin->stop();
		if (isVisible()) {
			spin->setStartValue(turn);
			spin->setEndValue(open ? 1.0 : 0.0);
			spin->start();
		} else {
			turn = open ? 1.0 : 0.0;
		}
		setAccessibleDescription(open ? QString() : summary);
		QAccessible::State changed;
		changed.expanded = true;
		changed.collapsed = true;
		QAccessibleStateChangeEvent event(this, changed);
		QAccessible::updateAccessibility(&event);
	});
}

void Disclosure::setSummary(const QString &text)
{
	summary = text;
	if (!isChecked())
		setAccessibleDescription(summary);
	update();
}

QSize Disclosure::sizeHint() const
{
	QFont bold = font();
	bold.setWeight(QFont::DemiBold);
	int w = QFontMetrics(bold).horizontalAdvance(text()) + 12 + KNOB;
	if (!summary.isEmpty())
		w += fontMetrics().horizontalAdvance(summary) + 12;
	return QSize(w, CONTROL_H);
}

QSize Disclosure::minimumSizeHint() const
{
	QFont bold = font();
	bold.setWeight(QFont::DemiBold);
	return QSize(QFontMetrics(bold).horizontalAdvance(text()) + 12 + KNOB, CONTROL_H);
}

void Disclosure::enterEvent(QEnterEvent *event)
{
	hovered = true;
	update();
	QAbstractButton::enterEvent(event);
}

void Disclosure::leaveEvent(QEvent *event)
{
	hovered = false;
	update();
	QAbstractButton::leaveEvent(event);
}

void Disclosure::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
		click();
		return;
	}
	QAbstractButton::keyPressEvent(event);
}

void Disclosure::paintEvent(QPaintEvent *)
{
	const Theme t = Theme::of(this);
	const QStringList rgb = t.fgRgb.split(',');
	const QColor fg(rgb.value(0).toInt(), rgb.value(1).toInt(), rgb.value(2).toInt());
	const bool lit = isEnabled() && (hovered || hasFocus() || isChecked());
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	Mirror mirror(p, this);

	// The round button at the right edge, filled as the language chips are.
	const QRectF knob(width() - KNOB, (height() - KNOB) / 2.0, KNOB, KNOB);
	QColor bg = fg;
	bg.setAlpha(isDown() ? 36 : hovered ? 26 : 13);
	p.setPen(hasFocus() ? QPen(QColor(t.brand), 2) : QPen(Qt::NoPen));
	p.setBrush(bg);
	p.drawEllipse(knob.adjusted(1, 1, -1, -1));

	QColor ink = fg;
	ink.setAlpha(!isEnabled() ? 90 : lit ? 230 : 170);
	QPen chevron(ink, 1.6);
	chevron.setCapStyle(Qt::RoundCap);
	chevron.setJoinStyle(Qt::RoundJoin);
	p.save();
	p.translate(knob.center());
	p.rotate(180.0 * turn);
	p.setPen(chevron);
	p.setBrush(Qt::NoBrush);
	const QPointF pts[3] = {{-5, -2.5}, {0, 2.5}, {5, -2.5}};
	p.drawPolyline(pts, 3);
	p.restore();

	// The name where the rows' names start: muted until pointed at, focused
	// or open.
	QFont bold = font();
	bold.setWeight(QFont::DemiBold);
	p.setFont(bold);
	const QFontMetrics bm = p.fontMetrics();
	const int nameW = qMin(bm.horizontalAdvance(text()) + 1, int(knob.left()) - 12);
	p.setPen(lit ? palette().text().color() : QColor(t.muted));
	mirror.text(QRect(0, 0, nameW, height()), Qt::AlignLeft | Qt::AlignVCenter,
		    bm.elidedText(text(), Qt::ElideRight, nameW));

	// Folded: what is inside, ending beside the chevron.
	if (!isChecked() && !summary.isEmpty()) {
		const int right = int(knob.left()) - 10, left = nameW + 16;
		if (right - left > 24) {
			p.setFont(font());
			p.setPen(QColor(t.muted));
			mirror.text(QRect(left, 0, right - left, height()), Qt::AlignRight | Qt::AlignVCenter,
				    p.fontMetrics().elidedText(summary, Qt::ElideRight, right - left));
		}
	}
}

ScriptRow::ScriptRow(const QDateTime &when, const QString &preview, const QString &detail, QWidget *parent)
	: QFrame(parent)
{
	setProperty("role", "scriptrow");
	setProperty("selected", false);
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::TabFocus);
	auto *h = new QHBoxLayout(this);
	h->setContentsMargins(10, 8, 12, 8);
	h->setSpacing(12);

	auto *badge = new QLabel;
	badge->setProperty("role", "badge");
	badge->setAlignment(Qt::AlignCenter);
	badge->setFixedSize(44, 46);
	const Theme t = Theme::of(this);
	if (preview.isEmpty())
		badge->setText(QStringLiteral("<span style='font-size:15pt;'>∅</span>"));
	else if (when.isValid())
		badge->setText(QStringLiteral("<div style='font-size:8pt; font-weight:600; letter-spacing:1px; color:%1;'>%2</div>"
					      "<div style='font-size:14pt; font-weight:600;'>%3</div>")
				       .arg(t.brand, QLocale::c().toString(when, "MMM").toUpper(), when.toString("dd")));
	else
		badge->setText(QStringLiteral("<span style='font-size:14pt;'>—</span>"));
	h->addWidget(badge);

	auto *v = new QVBoxLayout;
	v->setSpacing(2);
	auto *text = new ElidedLabel;
	QFont f = text->font();
	f.setItalic(!preview.isEmpty());
	scaleFont(f, 1.05);
	text->setFont(f);
	text->setTextInteractionFlags(Qt::NoTextInteraction);
	text->setElideMode(Qt::ElideRight);
	text->setFullText(preview.isEmpty() ? tr("No script") : preview);
	text->setToolTip(QString());
	text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	v->addWidget(text);
	// Under them, in the small upper-case type, cut short as they are in a
	// narrow dock.
	auto *tag = new ElidedLabel;
	tag->setProperty("role", preview.isEmpty() ? "eyebrow" : "scripttag");
	tag->setFont(eyebrow_font(tag->font()));
	tag->setTextInteractionFlags(Qt::NoTextInteraction);
	tag->setElideMode(Qt::ElideRight);
	tag->setFullText(detail);
	tag->setToolTip(QString());
	tag->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	v->addWidget(tag);
	h->addLayout(v, 1);
}

void ScriptRow::setSelected(bool on)
{
	setProperty("selected", on);
	repolish(this);
}

void ScriptRow::mousePressEvent(QMouseEvent *event)
{
	QFrame::mousePressEvent(event);
	emit clicked();
}

void ScriptRow::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
		emit clicked();
		return;
	}
	QFrame::keyPressEvent(event);
}

Card::Card(QWidget *parent) : QFrame(parent)
{
	setProperty("role", "card");
	rows = new QVBoxLayout(this);
	rows->setContentsMargins(14, 4, 14, 4);
	rows->setSpacing(0);
}

void Card::addRow(QWidget *row)
{
	auto *h = new QHBoxLayout;
	h->setContentsMargins(0, 0, 0, 0);
	h->addWidget(row);
	addLayoutRow(h);
}

void Card::addLayoutRow(QLayout *row)
{
	if (count++ > 0)
		rows->addWidget(rule());
	auto *pad = new QVBoxLayout;
	pad->setContentsMargins(0, 10, 0, 10);
	pad->addLayout(row);
	rows->addLayout(pad);
}

WorkspaceMark::WorkspaceMark(int side_, QWidget *parent) : QWidget(parent), side(side_)
{
	setFixedSize(side, side);
}

void WorkspaceMark::setWorkspace(const Workspace &w, const QImage &i)
{
	workspace = w;
	icon = i;
	update();
}

void WorkspaceMark::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	paintWorkspaceMark(p, QRectF(0, 0, side, side), workspace, icon, this);
}

void paintWorkspaceMark(QPainter &p, const QRectF &box, const Workspace &workspace, const QImage &icon, const QWidget *on)
{
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	const qreal side = box.width();
	const qreal radius = qRound(side * 0.29);
	QPainterPath tile;
	tile.addRoundedRect(box, radius, radius);
	QColor ink = on->palette().text().color();
	auto inked = [ink](int alpha) {
		QColor c = ink;
		c.setAlpha(alpha);
		return c;
	};
	auto hairline = [&]() {
		p.setClipping(false);
		p.setPen(QPen(inked(26), 1));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
	};
	p.setPen(Qt::NoPen);
	if (!icon.isNull()) {
		// The icon fills the square, cropped about its centre.
		const int crop = qMin(icon.width(), icon.height());
		const QRectF from((icon.width() - crop) / 2.0, (icon.height() - crop) / 2.0, crop, crop);
		p.setClipPath(tile);
		p.fillRect(box, inked(15));
		p.drawImage(box, icon, from);
		hairline();
		p.restore();
		return;
	}
	if (workspace.personal) {
		p.fillPath(tile, inked(23));
		// A person, as the dashboard's icon: a head over shoulders, on a
		// 24-unit grid, drawn at 55 % of the tile.
		const qreal unit = side * 0.55 / 24.0;
		QPainterPath person;
		person.moveTo(20, 21);
		person.lineTo(20, 19);
		person.arcTo(QRectF(12, 15, 8, 8), 0, 90);
		person.lineTo(8, 15);
		person.arcTo(QRectF(4, 15, 8, 8), 90, 90);
		person.lineTo(4, 21);
		person.addEllipse(QPointF(12, 7), 4, 4);
		p.save();
		p.translate(box.left() + (side - 24 * unit) / 2.0, box.top() + (side - 24 * unit) / 2.0);
		p.scale(unit, unit);
		p.setPen(QPen(inked(178), qMax(1.6, 1.1 / unit), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(Qt::NoBrush);
		p.drawPath(person);
		p.restore();
		hairline();
		p.restore();
		return;
	}
	// Initials in the workspace's colour on the same colour at 22 %; the
	// colour is deeper on a light theme, to stay readable.
	const bool dark = on->palette().window().color().lightness() < 128;
	const QColor colour = QColor::fromHsvF(float(workspace.hue() / 360.0), dark ? 0.5f : 0.62f, dark ? 0.86f : 0.5f);
	QColor wash = colour;
	wash.setAlphaF(0.22f);
	p.fillPath(tile, wash);
	QFont f = on->font();
	f.setPixelSize(qMax(7, qRound(side * 0.39)));
	f.setWeight(QFont::DemiBold);
	p.setFont(f);
	p.setPen(colour);
	p.drawText(box, Qt::AlignCenter, workspace.initials());
	p.restore();
}

// The header pill's measures: its height, the mark's side and inset, and
// the chevron's width.
static const int WS_H = 28, WS_MARK = 20, WS_INSET = 4, WS_GAP = 8, WS_CHEVRON = 8, WS_PAD_R = 10, WS_NAME_MAX = 240;

WorkspaceButton::WorkspaceButton(QWidget *parent) : QAbstractButton(parent), spinner(new QVariantAnimation(this))
{
	setCursor(Qt::PointingHandCursor);
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	spinner->setStartValue(0.0);
	spinner->setEndValue(360.0);
	spinner->setDuration(900);
	spinner->setLoopCount(-1);
	connect(spinner, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
		spin = v.toReal();
		update();
	});
}

void WorkspaceButton::setWorkspace(const Workspace &w, const QImage &i, const QString &l)
{
	const QString shown = l.isEmpty() ? w.name : l;
	const bool resized = shown != label;
	workspace = w;
	icon = i;
	label = shown;
	setToolTip(tr("Workspace: %1").arg(label));
	setAccessibleName(tr("Workspace: %1").arg(label));
	if (resized)
		updateGeometry();
	update();
}

void WorkspaceButton::setBusy(bool on)
{
	if (on == (spinner->state() == QAbstractAnimation::Running))
		return;
	if (on)
		spinner->start();
	else
		spinner->stop();
	update();
}

void WorkspaceButton::setOpen(bool on)
{
	open = on;
	update();
}

static QFont name_font(const QFont &base)
{
	QFont f = base;
	f.setWeight(QFont::DemiBold);
	return f;
}

QSize WorkspaceButton::sizeHint() const
{
	// A pixel or two to spare: the name is elided at a hair under its own
	// measure.
	const int text = qMin(WS_NAME_MAX, QFontMetrics(name_font(font())).horizontalAdvance(label) + 2);
	return QSize(WS_INSET + WS_MARK + WS_GAP + text + WS_GAP + WS_CHEVRON + WS_PAD_R, WS_H);
}

QSize WorkspaceButton::minimumSizeHint() const
{
	// The mark and the chevron.
	return QSize(WS_INSET + WS_MARK + 6 + WS_CHEVRON + WS_PAD_R, WS_H);
}

void WorkspaceButton::enterEvent(QEnterEvent *event)
{
	hovered = true;
	update();
	QAbstractButton::enterEvent(event);
}

void WorkspaceButton::leaveEvent(QEvent *event)
{
	hovered = false;
	update();
	QAbstractButton::leaveEvent(event);
}

void WorkspaceButton::paintEvent(QPaintEvent *)
{
	const Theme t = Theme::of(this);
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
	// Quiet at rest, a shade more on hover, more again pressed or open.
	const int fill = open || isDown() ? 28 : hovered ? 20 : 10;
	p.setPen(hasFocus() ? QPen(QColor(t.brand), 1.5) : QPen(Qt::NoPen));
	p.setBrush(fg_of(t, fill));
	p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
	Mirror mirror(p, this);

	// The mark on its own, no ring: the pill around it is frame enough.
	const QRectF mark(WS_INSET, (height() - WS_MARK) / 2.0, WS_MARK, WS_MARK);
	mirror.upright(mark, [&](const QRectF &at) { paintWorkspaceMark(p, at, workspace, icon, this); });

	const int chevronX = width() - WS_PAD_R - WS_CHEVRON;
	const int textX = int(mark.right()) + WS_GAP, textEnd = chevronX - WS_GAP;
	const QFont nf = name_font(font());
	const QFontMetrics fm(nf);
	// Too narrow for a few letters: the mark alone says it.
	if (textEnd - textX >= fm.horizontalAdvance(QStringLiteral("Wor…"))) {
		p.setFont(nf);
		p.setPen(fg_of(t, isEnabled() ? 230 : 110));
		mirror.text(QRect(textX, 0, textEnd - textX, height()), Qt::AlignVCenter | Qt::AlignLeft,
			    fm.elidedText(label, Qt::ElideRight, textEnd - textX));
	}

	QPen pen(fg_of(t, hovered || open ? 210 : 150), 1.6);
	pen.setCapStyle(Qt::RoundCap);
	pen.setJoinStyle(Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	const qreal cy = height() / 2.0, cx = chevronX + WS_CHEVRON / 2.0;
	if (spinner->state() == QAbstractAnimation::Running) {
		// Waiting for the browser: three quarters of a ring, turning.
		const QRectF arc(cx - 4.5, cy - 4.5, 9, 9);
		p.drawArc(arc, int(-spin * 16), 270 * 16);
		return;
	}
	// Down, or up while the menu is open.
	const qreal dy = open ? -2.5 : 2.5;
	const QPointF pts[3] = {{qreal(chevronX), cy - dy}, {cx, cy + dy}, {qreal(chevronX + WS_CHEVRON), cy - dy}};
	p.drawPolyline(pts, 3);
}

WorkspaceRow::WorkspaceRow(const Workspace &w, const QImage &i, const QString &l, const QString &p, bool c,
			   QWidget *parent)
	: QAbstractButton(parent),
	  workspace(w),
	  icon(i),
	  label(l),
	  plan(p),
	  current(c)
{
	setMouseTracking(true);
	setFocusPolicy(Qt::StrongFocus);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setAccessibleName(current ? tr("%1, in use").arg(label) : label);
	if (!current)
		setAccessibleDescription(tr("Press Delete to remove it from this OBS"));
}

void WorkspaceRow::setSwitchable(bool on)
{
	switchable = on;
	update();
}

QSize WorkspaceRow::sizeHint() const
{
	return QSize(260, 40);
}

QRectF WorkspaceRow::forgetRect() const
{
	return QRectF(width() - 34, (height() - 22) / 2.0, 22, 22);
}

void WorkspaceRow::enterEvent(QEnterEvent *event)
{
	hovered = true;
	update();
	QAbstractButton::enterEvent(event);
}

void WorkspaceRow::leaveEvent(QEvent *event)
{
	hovered = overForget = false;
	update();
	QAbstractButton::leaveEvent(event);
}

void WorkspaceRow::mouseMoveEvent(QMouseEvent *event)
{
	const bool over = !current && forgetRect().contains(unmirrored(this, event->position()));
	if (over != overForget) {
		overForget = over;
		update();
	}
	QAbstractButton::mouseMoveEvent(event);
}

void WorkspaceRow::mousePressEvent(QMouseEvent *event)
{
	pressedForget = !current && forgetRect().contains(unmirrored(this, event->position()));
	if (pressedForget) {
		event->accept();
		return;
	}
	QAbstractButton::mousePressEvent(event);
}

void WorkspaceRow::mouseReleaseEvent(QMouseEvent *event)
{
	if (pressedForget) {
		pressedForget = false;
		event->accept();
		if (forgetRect().contains(unmirrored(this, event->position())))
			emit forgetRequested();
		return;
	}
	QAbstractButton::mouseReleaseEvent(event);
}

void WorkspaceRow::keyPressEvent(QKeyEvent *event)
{
	if (!current && (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace)) {
		emit forgetRequested();
		return;
	}
	if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
		click();
		return;
	}
	QAbstractButton::keyPressEvent(event);
}

bool WorkspaceRow::event(QEvent *e)
{
	if (e->type() == QEvent::ToolTip) {
		const auto *help = static_cast<QHelpEvent *>(e);
		const QString tip = !current && forgetRect().contains(unmirrored(this, help->pos())) ? tr("Remove from this OBS")
				    : current					   ? tr("In use")
				    : switchable				   ? tr("Switch to %1").arg(label)
										   : tr("Stop captions to switch the workspace.");
		QToolTip::showText(help->globalPos(), tip, this);
		return true;
	}
	return QAbstractButton::event(e);
}

void WorkspaceRow::paintEvent(QPaintEvent *)
{
	const Theme t = Theme::of(this);
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	// Highlighted as a menu row: the menu's blue, its text colour on it.
	const bool lit = (hovered || hasFocus()) && (switchable || current) && !overForget;
	QColor ink = lit ? menu_on_text(t) : fg_of(t, switchable || current ? 235 : 110);
	QColor quiet = lit ? menu_on_text(t) : QColor(t.muted);
	if (lit) {
		p.setPen(Qt::NoPen);
		p.setBrush(menu_on(t));
		p.drawRoundedRect(QRectF(rect()).adjusted(2, 1, -2, -1), 9, 9);
	} else if (hovered || hasFocus()) {
		p.setPen(Qt::NoPen);
		p.setBrush(fg_of(t, 13));
		p.drawRoundedRect(QRectF(rect()).adjusted(2, 1, -2, -1), 9, 9);
	}
	Mirror mirror(p, this);

	const int side = 24;
	const QRectF mark(12, (height() - side) / 2.0, side, side);
	if (current) {
		QColor ring = lit ? menu_on_text(t) : QColor(t.brand);
		ring.setAlpha(lit ? 150 : 120);
		p.setPen(QPen(ring, 1.2));
		p.setBrush(Qt::NoBrush);
		const qreal r = qRound(side * 0.29) + 2;
		p.drawRoundedRect(mark.adjusted(-1.9, -1.9, 1.9, 1.9), r, r);
	}
	if (!switchable && !current)
		p.setOpacity(0.5);
	mirror.upright(mark, [&](const QRectF &at) { paintWorkspaceMark(p, at, workspace, icon, this); });
	p.setOpacity(1);

	// What the right end holds: the tick, or the ✕ while hovered.
	const int endX = width() - 40;
	int x = int(mark.right()) + 10;
	QFont nameFont = font();
	if (current)
		nameFont.setWeight(QFont::DemiBold);
	QFont chipFont = font();
	chipFont.setPixelSize(10);
	chipFont.setWeight(QFont::DemiBold);
	const QFontMetrics nm(nameFont), cm(chipFont);
	const int chipW = plan.isEmpty() ? 0 : cm.horizontalAdvance(plan) + 12;
	const int nameRoom = endX - x - (chipW ? chipW + 8 : 0);
	// Room for the name first: the plan gives way when it is short of it.
	const bool showChip = chipW && nameRoom >= qMin(nm.horizontalAdvance(label), 90);
	const int room = showChip ? nameRoom : endX - x;
	const QString name = nm.elidedText(label, Qt::ElideRight, room);
	p.setFont(nameFont);
	p.setPen(ink);
	mirror.text(QRect(x, 0, room, height()), Qt::AlignVCenter | Qt::AlignLeft, name);
	if (showChip) {
		const int cx = x + nm.horizontalAdvance(name) + 8;
		const QRectF chip(cx, (height() - 16) / 2.0, chipW, 16);
		QColor bg = lit ? menu_on_text(t) : QColor(t.brand);
		bg.setAlpha(lit ? 40 : 46);
		p.setPen(Qt::NoPen);
		p.setBrush(bg);
		p.drawRoundedRect(chip, 8, 8);
		p.setFont(chipFont);
		p.setPen(lit ? menu_on_text(t) : QColor(t.brand));
		mirror.text(chip, Qt::AlignCenter, plan);
	}

	QPen line(quiet, 1.7);
	line.setCapStyle(Qt::RoundCap);
	line.setJoinStyle(Qt::RoundJoin);
	const QPointF c = forgetRect().center();
	if (current) {
		line.setColor(lit ? menu_on_text(t) : QColor(t.brand));
		p.setPen(line);
		// A tick is a tick either way round.
		mirror.upright(forgetRect(), [&](const QRectF &at) {
			const QPointF m = at.center();
			const QPointF tick[3] = {{m.x() - 5, m.y()}, {m.x() - 1.5, m.y() + 3.5}, {m.x() + 5, m.y() - 3.5}};
			p.drawPolyline(tick, 3);
		});
	} else if (hovered || hasFocus()) {
		if (overForget) {
			p.setPen(Qt::NoPen);
			p.setBrush(fg_of(t, 30));
			p.drawEllipse(forgetRect());
			line.setColor(fg_of(t, 230));
		}
		p.setPen(line);
		p.drawLine(QPointF(c.x() - 3.5, c.y() - 3.5), QPointF(c.x() + 3.5, c.y() + 3.5));
		p.drawLine(QPointF(c.x() + 3.5, c.y() - 3.5), QPointF(c.x() - 3.5, c.y() + 3.5));
	}
}

IconButton::IconButton(const QString &k, const QString &name, QWidget *parent)
	: QAbstractButton(parent),
	  kind(k),
	  turn(new QVariantAnimation(this))
{
	setFixedSize(sizeHint());
	setCursor(Qt::PointingHandCursor);
	setToolTip(name);
	setAccessibleName(name);
	turn->setDuration(420);
	turn->setEasingCurve(QEasingCurve::OutCubic);
	connect(turn, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
		angle = v.toReal();
		update();
	});
}

void IconButton::setBadge(bool on)
{
	badged = on;
	update();
}

void IconButton::enterEvent(QEnterEvent *event)
{
	hovered = true;
	// The gear's teeth repeat every 45°: it turns one tooth and rests as
	// it was.
	if (kind == QLatin1String("gear")) {
		turn->stop();
		turn->setStartValue(0.0);
		turn->setEndValue(45.0);
		turn->start();
	}
	update();
	QAbstractButton::enterEvent(event);
}

void IconButton::leaveEvent(QEvent *event)
{
	hovered = false;
	update();
	QAbstractButton::leaveEvent(event);
}

void IconButton::paintEvent(QPaintEvent *)
{
	const Theme t = Theme::of(this);
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
	QColor disc = isChecked() ? QColor(t.brand) : fg_of(t, 0);
	if (isChecked())
		disc.setAlpha(isDown() ? 70 : hovered ? 56 : 42);
	else
		disc.setAlpha(isDown() ? 30 : hovered ? 20 : 0);
	p.setPen(hasFocus() ? QPen(QColor(t.brand), 1.5) : QPen(Qt::NoPen));
	p.setBrush(disc);
	p.drawEllipse(r);

	const QColor ink = isChecked() ? QColor(t.brand) : fg_of(t, !isEnabled() ? 80 : hovered || isDown() ? 230 : 165);
	const qreal px = 18;
	p.save();
	p.translate(width() / 2.0, height() / 2.0);
	p.rotate(angle);
	p.translate(-px / 2, -px / 2);
	p.scale(px / 24.0, px / 24.0);
	p.setPen(line_pen(ink));
	p.setBrush(Qt::NoBrush);
	draw_line_icon(p, kind);
	p.restore();

	if (badged) {
		// Something new behind it: a dot in the live colour, cut out of
		// the icon by a ring of the window's colour.
		const QPointF c(width() - 7.0, 7.0);
		p.setPen(QPen(palette().window().color(), 2));
		p.setBrush(QColor(t.live));
		p.drawEllipse(c, 3.6, 3.6);
	}
}

FitButton::FitButton(const QStringList &words, QWidget *parent) : QPushButton(parent)
{
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	setForms(words);
}

void FitButton::setForms(const QStringList &words)
{
	if (words == forms || words.isEmpty())
		return;
	forms = words;
	setAccessibleName(forms.first());
	updateGeometry();
	fit();
}

// Its padding and border, whatever it says now (its own size hint is by
// its forms, so the button's is asked for here).
int FitButton::chrome() const
{
	return QPushButton::sizeHint().width() - wordsWidth(this, text());
}

QSize FitButton::sizeHint() const
{
	const QSize s = QPushButton::sizeHint();
	return forms.isEmpty() ? s : QSize(wordsWidth(this, forms.first()) + chrome(), s.height());
}

QSize FitButton::minimumSizeHint() const
{
	const QSize s = QPushButton::sizeHint();
	return forms.isEmpty() ? s : QSize(wordsWidth(this, forms.last()) + chrome(), s.height());
}

void FitButton::resizeEvent(QResizeEvent *event)
{
	QPushButton::resizeEvent(event);
	fit();
}

void FitButton::changeEvent(QEvent *event)
{
	QPushButton::changeEvent(event);
	if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
		fit();
}

// The first of its forms that fits; the last, where none does. Something
// said for a moment (flash) stays until it is over.
void FitButton::fit()
{
	if (forms.isEmpty() || property("flashing").toBool())
		return;
	if (text().isEmpty())
		setText(forms.first()); // its padding and border are measured around words
	const int around = chrome();
	QString words = forms.last();
	for (const QString &form : forms)
		if (wordsWidth(this, form) + around <= width()) {
			words = form;
			break;
		}
	if (text() != words)
		setText(words);
}

FoldingRow::FoldingRow(QWidget *parent) : QWidget(parent), row(new QBoxLayout(QBoxLayout::LeftToRight, this))
{
	row->setContentsMargins(0, 0, 0, 0);
}

void FoldingRow::setRoom(QObject *part, int width)
{
	rooms.insert(part, width);
	fit();
}

void FoldingRow::setFoldedSide(QWidget *part, Qt::Alignment side)
{
	sides.insert(part, side);
}

bool FoldingRow::folded() const
{
	return row->direction() == QBoxLayout::TopToBottom;
}

// As narrow as its widest part alone.
QSize FoldingRow::minimumSizeHint() const
{
	int widest = 0;
	for (int i = 0; i < row->count(); i++)
		if (QLayoutItem *item = row->itemAt(i); !item->isEmpty())
			widest = qMax(widest, item->minimumSize().width());
	const QMargins around = row->contentsMargins();
	return QSize(widest + around.left() + around.right(), QWidget::minimumSizeHint().height());
}

void FoldingRow::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	fit();
}

// A part asks for another size (a button's new words), or was shown or
// hidden: folded or not, again.
bool FoldingRow::event(QEvent *event)
{
	if (event->type() == QEvent::LayoutRequest)
		fit();
	return QWidget::event(event);
}

void FoldingRow::fit()
{
	int need = 0, parts = 0;
	for (int i = 0; i < row->count(); i++) {
		QLayoutItem *item = row->itemAt(i);
		if (item->isEmpty())
			continue;
		QObject *part = item->widget() ? static_cast<QObject *>(item->widget()) : item->layout();
		int room = rooms.value(part, 0);
		if (room == HINT)
			room = item->widget() ? item->widget()->sizeHint().width() : item->sizeHint().width();
		need += qMax(item->minimumSize().width(), room);
		parts++;
	}
	// Whether it folds goes by the width alone, never by how it stands
	// now: its gap is the same folded or not, or it could fold and unfold
	// without end at one width.
	need += qMax(0, parts - 1) * row->spacing();
	const QMargins around = row->contentsMargins();
	const bool fold = width() - around.left() - around.right() < need;
	if (fold == folded())
		return;
	// Each part's place on its line: its own while side by side, the one
	// asked for while folded.
	for (int i = 0; i < row->count(); i++) {
		QLayoutItem *item = row->itemAt(i);
		QWidget *part = item->widget();
		if (!part || !sides.contains(part))
			continue;
		if (fold)
			unfolded.insert(part, item->alignment());
		item->setAlignment(fold ? sides.value(part) : unfolded.value(part));
	}
	row->setDirection(fold ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
}

FoldingRow *settingRow(const QString &name, const QString &note, QWidget *control)
{
	auto *w = new FoldingRow;
	QBoxLayout *h = w->box();
	h->setSpacing(12);
	auto *texts = new QVBoxLayout;
	texts->setSpacing(2);
	auto *title = new QLabel(name);
	title->setWordWrap(true);
	texts->addWidget(title);
	if (!note.isEmpty())
		texts->addWidget(muted(note));
	h->addLayout(texts, 1);
	if (control) {
		h->addWidget(control, 0, Qt::AlignVCenter);
		if (control->sizePolicy().horizontalPolicy() == QSizePolicy::Fixed) {
			// A switch: beside the words while they have any room at
			// all; under them, its own size.
			w->setFoldedSide(control, Qt::AlignLeft);
		} else {
			// A button or a list: beside the words, as wide as it asks
			// to be, while they have room to read in; under them, as
			// wide as the row. (It has no stretch beside them: one whose
			// policy ignores its own hint would get no width at all.)
			w->setRoom(texts, 110);
			w->setRoom(control, FoldingRow::HINT);
			w->setFoldedSide(control, Qt::Alignment());
		}
	}
	return w;
}

namespace {
// Between a row's name and what stands at its right end, between the
// things there, and between the name and them on a line of their own.
constexpr int NAME_GAP = 8, END_GAP = 6, LOWER_GAP = 2, PICTURE_GAP = 8;

// A label's words on one line, and wrapped into `width`.
int words_width(const QLabel *l)
{
	return l->fontMetrics().horizontalAdvance(l->text()) + 2;
}
int words_height(const QLabel *l, int width)
{
	if (words_width(l) <= width)
		return l->fontMetrics().lineSpacing();
	return l->fontMetrics().boundingRect(QRect(0, 0, qMax(1, width), 100000), Qt::TextWordWrap | Qt::AlignLeft, l->text()).height();
}
// Its longest word: the least a wrapped label can be drawn in. A word is
// what stands between two places the line may break: Japanese and Chinese
// have no spaces, and break after almost any letter.
int longest_word(const QLabel *l)
{
	const QString text = l->text();
	QTextBoundaryFinder breaks(QTextBoundaryFinder::Line, text);
	int widest = 0;
	qsizetype from = 0;
	for (qsizetype at = breaks.toNextBoundary(); at >= 0; at = breaks.toNextBoundary()) {
		const QString word = text.mid(from, at - from).trimmed();
		if (!word.isEmpty())
			widest = qMax(widest, l->fontMetrics().horizontalAdvance(word) + 2);
		from = at;
	}
	return widest;
}
// A label of plain words, which may wrap; anything else keeps its size.
QLabel *words_of(QWidget *w)
{
	auto *l = qobject_cast<QLabel *>(w);
	return l && !qobject_cast<ElidedLabel *>(w) && l->textFormat() != Qt::RichText ? l : nullptr;
}
// What a part takes on one line (a label's own hint is another once it wraps).
QSize one_line(QWidget *w)
{
	if (const QLabel *l = words_of(w))
		return QSize(words_width(l), l->fontMetrics().lineSpacing());
	return w->sizeHint().expandedTo(w->minimumSize()).boundedTo(w->maximumSize());
}
} // namespace

NameLine::NameLine(const QString &name, QWidget *parent) : QWidget(parent), label(new QLabel(name, this))
{
	QFont f = label->font();
	f.setWeight(QFont::DemiBold);
	label->setFont(f);
	startWithColumn(label);
	QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
	policy.setHeightForWidth(true);
	setSizePolicy(policy);
}

void NameLine::add(QWidget *w)
{
	w->setParent(this);
	end << w;
	w->installEventFilter(this);
	updateGeometry();
}

void NameLine::setLowerAlignment(Qt::Alignment side)
{
	lower = side;
	place(width(), true);
}

void NameLine::setEndStays(bool on)
{
	endStays = on;
	updateGeometry();
	place(width(), true);
}

void NameLine::setPicture(const Picture &draw)
{
	picture = draw;
	updateGeometry();
	place(width(), true);
	update();
}

int NameLine::pictureSize() const
{
	return qRound(QFontInfo(label->font()).pixelSize() * 1.5);
}

// By the row's width in letters, so the rows of a page have theirs, or not,
// together; and never where a long word would be cut for it.
int NameLine::pictureRoom(int width) const
{
	if (!picture || !endStays)
		return 0;
	const int room = pictureSize() + PICTURE_GAP, ends = endWidth();
	const bool fits = width >= 12 * QFontInfo(label->font()).pixelSize() &&
			  room + longest_word(label) + (ends ? NAME_GAP + ends : 0) <= width;
	return fits ? room : 0;
}

void NameLine::paintEvent(QPaintEvent *event)
{
	QWidget::paintEvent(event);
	if (!pictured())
		return;
	QPainter p(this);
	const int size = pictureSize();
	// On the name's first line.
	const int line = label->fontMetrics().lineSpacing();
	const int first = label->wordWrap() ? label->y() + line / 2 : height() / 2;
	const int x = layoutDirection() == Qt::RightToLeft ? width() - size : 0;
	picture(p, QRectF(x, first - size / 2.0, size, size), label->palette().color(QPalette::WindowText));
}

int NameLine::nameWidth() const
{
	return words_width(label);
}

// Everything at the right end, shown or not.
int NameLine::endWidth() const
{
	int w = 0;
	for (QWidget *e : end)
		w += (w ? END_GAP : 0) + one_line(e).width();
	return w;
}

int NameLine::heightForWidth(int width) const
{
	return place(width, false);
}

QSize NameLine::sizeHint() const
{
	const int ends = endWidth();
	return QSize(pictureRoom(100000) + nameWidth() + (ends ? NAME_GAP + ends : 0), place(100000, false));
}

QSize NameLine::minimumSizeHint() const
{
	int w = longest_word(label);
	if (endStays) {
		const int ends = endWidth();
		return QSize(w + (ends ? NAME_GAP + ends : 0), place(100000, false));
	}
	for (QWidget *e : end)
		w = qMax(w, words_of(e) ? longest_word(words_of(e)) : one_line(e).width());
	return QSize(w, place(100000, false));
}

void NameLine::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	place(width(), true);
}

// One of its parts asks for another size (new words), or was shown or
// hidden: placed again.
bool NameLine::event(QEvent *event)
{
	if (event->type() == QEvent::LayoutRequest) {
		updateGeometry();
		place(width(), true);
	}
	return QWidget::event(event);
}

bool NameLine::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)
		place(width(), true);
	return QWidget::eventFilter(watched, event);
}

int NameLine::place(int width, bool move) const
{
	auto wrap = [move](QLabel *l, bool on) {
		if (move && l->wordWrap() != on)
			l->setWordWrap(on);
	};
	const int name = nameWidth(), ends = endWidth();
	int tallest = label->fontMetrics().lineSpacing();
	for (QWidget *e : end)
		tallest = qMax(tallest, one_line(e).height());
	if (name + (ends ? NAME_GAP + ends : 0) <= width || endStays) {
		// One line: the name at the left, the rest at the right end. Where
		// the rest stays there in a narrow dock, the name wraps beside it,
		// its first line where its only line is.
		const int start = pictureRoom(width);
		const int beside = qMax(1, width - start - (ends ? NAME_GAP + ends : 0));
		const bool wraps = name > beside;
		const int line = label->fontMetrics().lineSpacing();
		const int inset = qMax(0, (CONTROL_H - line) / 2);
		const int high = wraps ? qMax(qMax(CONTROL_H, tallest), 2 * inset + words_height(label, beside))
				       : qMax(CONTROL_H, tallest);
		const int first = qMax(CONTROL_H, tallest);
		int left = width;
		bool any = false;
		for (int i = int(end.size()) - 1; i >= 0; i--) {
			QWidget *e = end[i];
			if (e->isHidden())
				continue;
			const QSize s = one_line(e);
			left -= s.width() + (any ? END_GAP : 0);
			any = true;
			if (move) {
				if (QLabel *l = words_of(e))
					wrap(l, false);
				put(e, this, width, left, (first - s.height()) / 2, s.width(), s.height());
			}
		}
		if (move) {
			wrap(label, wraps);
			if (wraps)
				put(label, this, width, start, inset, beside, high - 2 * inset);
			else
				put(label, this, width, start, 0, qBound(0, (any ? left - NAME_GAP : width) - start, width), high);
		}
		return high;
	}
	// Two: the name where it stands on one line, the rest under it.
	const int line = label->fontMetrics().lineSpacing();
	const int inset = qMax(0, (CONTROL_H - line) / 2);
	int y = inset;
	const int nameHigh = words_height(label, width);
	if (move) {
		wrap(label, name > width);
		put(label, this, width, 0, y, width, nameHigh);
	}
	y += nameHigh;
	if (end.isEmpty())
		return y + inset;
	y += LOWER_GAP;
	// The rest in rows, each as many as fit; words wider than the row wrap.
	struct Part {
		QWidget *w;
		QSize size;
	};
	QList<Part> row;
	int rowWide = 0, rowHigh = 0;
	auto flush = [&]() {
		int x = lower.testFlag(Qt::AlignRight) ? width - rowWide : 0;
		for (const Part &p : row) {
			if (move && !p.w->isHidden())
				put(p.w, this, width, x, y + (rowHigh - p.size.height()) / 2, p.size.width(), p.size.height());
			x += p.size.width() + END_GAP;
		}
		y += rowHigh;
		row.clear();
		rowWide = rowHigh = 0;
	};
	for (QWidget *e : end) {
		QSize s = one_line(e);
		if (QLabel *l = words_of(e)) {
			const bool wraps = s.width() > width;
			wrap(l, wraps);
			if (wraps)
				s = QSize(width, words_height(l, width));
		}
		if (!row.isEmpty() && rowWide + END_GAP + s.width() > width) {
			flush();
			y += LOWER_GAP;
		}
		rowWide += (row.isEmpty() ? 0 : END_GAP) + s.width();
		rowHigh = qMax(rowHigh, s.height());
		row << Part{e, s};
	}
	flush();
	return y + inset;
}

OptionsLine::OptionsLine(QWidget *c, QWidget *parent) : QWidget(parent), chip(c)
{
	chip->setParent(this);
	chip->installEventFilter(this);
	QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
	policy.setHeightForWidth(true);
	setSizePolicy(policy);
}

void OptionsLine::add(QWidget *w)
{
	w->setParent(this);
	end << w;
	w->installEventFilter(this);
	updateGeometry();
}

void OptionsLine::setEndRoom(int width)
{
	if (endRoom == width)
		return;
	endRoom = width;
	updateGeometry();
	place(this->width(), true);
}

int OptionsLine::heightForWidth(int width) const
{
	return place(width, false);
}

QSize OptionsLine::sizeHint() const
{
	int ends = 0;
	for (QWidget *e : end)
		ends += (ends ? END_GAP : 0) + e->sizeHint().width();
	return QSize(chip->sizeHint().width() + (ends ? NAME_GAP + ends : 0), place(100000, false));
}

QSize OptionsLine::minimumSizeHint() const
{
	return QSize(chip->minimumSizeHint().width(), place(100000, false));
}

void OptionsLine::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	place(width(), true);
}

bool OptionsLine::event(QEvent *event)
{
	if (event->type() == QEvent::LayoutRequest) {
		updateGeometry();
		place(width(), true);
	}
	return QWidget::event(event);
}

bool OptionsLine::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)
		place(width(), true);
	return QWidget::eventFilter(watched, event);
}

int OptionsLine::place(int width, bool move) const
{
	const QSize chipAsks = chip->sizeHint();
	const auto *hugging = qobject_cast<const LanguageChip *>(chip);
	const int chipLeast = qMin(qMax(chip->minimumSizeHint().width(), hugging ? hugging->severalWidth() : 0), chipAsks.width());
	const int chipHigh = chipAsks.height();
	// As wide as its words, in the room it has.
	auto chipWide = [&](int room) {
		return qBound(0, hugging ? hugging->hugWidth(room) : qMin(chipAsks.width(), room), width);
	};
	// Everything at the right end, shown or not, and what shows of it.
	int all = 0, shown = 0, count = 0, tallest = 0;
	for (QWidget *e : end) {
		const QSize s = e->sizeHint();
		all += (all ? END_GAP : 0) + s.width();
		tallest = qMax(tallest, s.height());
		if (!e->isHidden()) {
			shown += (count ? END_GAP : 0) + s.width();
			count++;
		}
	}
	const bool two = !end.isEmpty() && chipLeast + NAME_GAP + qMax(all, endRoom) > width;
	// The right end's room, kept whatever shows there.
	const int kept = end.isEmpty() ? 0 : NAME_GAP + (endRoom > 0 ? endRoom : all);
	if (move)
		twoLines = two;
	// The right end from the right edge, in `room`: each thing its own
	// width, or all a little narrower where the line is that short of them
	// (a link is drawn whole in less than it asks for). Returns where the
	// first begins.
	auto placeEnd = [&](int y, int high, int room) {
		const int over = qMax(0, shown - qMax(0, room));
		int left = width, n = count, cut = over;
		for (int i = int(end.size()) - 1; i >= 0; i--) {
			QWidget *e = end[i];
			if (e->isHidden())
				continue;
			const QSize s = e->sizeHint();
			const int less = n > 0 ? (cut + n - 1) / n : 0;
			cut -= less;
			n--;
			const int w = qMax(1, s.width() - less);
			left -= w + (left < width ? END_GAP : 0);
			if (move)
				put(e, this, width, left, y + (high - s.height()) / 2, w, s.height());
		}
		return left;
	};
	if (!two) {
		const int high = qMax(chipHigh, tallest);
		const int left = placeEnd(0, high, width - chipLeast - NAME_GAP);
		if (move)
			put(chip, this, width, 0, (high - chipHigh) / 2,
			    chipWide(qMin(width - kept, count ? left - NAME_GAP : width)), chipHigh);
		return high;
	}
	if (move)
		put(chip, this, width, 0, 0, chipWide(width), chipHigh);
	placeEnd(chipHigh + LOWER_GAP, tallest, width);
	return chipHigh + LOWER_GAP + tallest;
}

void ReloadingCombo::showPopup()
{
	emit aboutToShowPopup();
	QComboBox::showPopup();
	// The list inside the window the dock is in (OBS's, or its own when
	// floating): no taller than it, and moved in where it would stick out.
	QWidget *popup = view()->window();
	if (popup == window())
		return;
	const QRect bounds = window()->geometry().adjusted(0, 8, 0, -8);
	QRect g = popup->geometry();
	if (g.height() > bounds.height())
		g.setHeight(bounds.height());
	if (g.bottom() > bounds.bottom())
		g.moveBottom(bounds.bottom());
	if (g.top() < bounds.top())
		g.moveTop(bounds.top());
	if (g != popup->geometry())
		popup->setGeometry(g);
}

namespace {

// To a screen reader a chip is what the dock names it ("Translate: Polish",
// with its row as the description). Qt's own interface for a combo box
// gives its current item's text as the name on macOS and Linux, whatever
// name was set: two chips that both show As spoken read the same.
class ChipAccessible : public QAccessibleWidget {
public:
	explicit ChipAccessible(QWidget *w) : QAccessibleWidget(w, QAccessible::ComboBox) {}

	QString text(QAccessible::Text t) const override
	{
		auto *chip = static_cast<LanguageChip *>(widget());
		switch (t) {
		case QAccessible::Name:
			return chip->accessibleName().isEmpty() ? chip->currentText() : chip->accessibleName();
		case QAccessible::Description:
			return chip->accessibleDescription();
		case QAccessible::Value:
			// Its name says what it is set to (or, for one the dock
			// names by its field, its description does).
			return QString();
		default:
			return QAccessibleWidget::text(t);
		}
	}

	QAccessible::State state() const override
	{
		QAccessible::State s = QAccessibleWidget::state();
		s.hasPopup = true;
		return s;
	}

	// The list it opens is a window of its own, or a picker.
	int childCount() const override { return 0; }
	QAccessibleInterface *child(int) const override { return nullptr; }
	int indexOfChild(const QAccessibleInterface *) const override { return -1; }

	QStringList actionNames() const override { return {showMenuAction(), pressAction()}; }

	void doAction(const QString &action) override
	{
		if (action == showMenuAction() || action == pressAction())
			static_cast<LanguageChip *>(widget())->showPopup();
	}
};

QAccessibleInterface *chipAccessible(const QString &className, QObject *object)
{
	if (className == QLatin1String("ui::LanguageChip") && object && object->isWidgetType())
		return new ChipAccessible(static_cast<QWidget *>(object));
	return nullptr;
}

} // namespace

LanguageChip::LanguageChip(QWidget *parent) : ReloadingCombo(parent), mark(QStringLiteral("文A"))
{
	static const bool registered = (QAccessible::installFactory(chipAccessible), true);
	(void)registered;
	setCursor(Qt::PointingHandCursor);
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	setAttribute(Qt::WA_Hover);
	connect(this, &QComboBox::currentIndexChanged, this, [this]() { updateGeometry(); update(); });
}

void LanguageChip::setFlags(const QHash<QString, QString> &f)
{
	flags = f;
	updateGeometry();
	update();
}

void LanguageChip::setMark(const QString &m)
{
	mark = m;
	updateGeometry();
	update();
}

void LanguageChip::setMore(int n)
{
	if (n == more)
		return;
	more = n;
	updateGeometry();
	update();
}

void LanguageChip::setSentence(const Sentence &s)
{
	if (s == sentence)
		return;
	sentence = s;
	updateGeometry();
	update();
}

void LanguageChip::setMultiSelect(bool on)
{
	multi = on;
	setProperty("multiSelect", on);
	// After the combo box's own filters (view() makes them), so this one
	// sees the clicks first.
	view()->installEventFilter(this);
	view()->viewport()->installEventFilter(this);
}

void LanguageChip::setOpener(const std::function<void()> &open)
{
	opener = open;
}

void LanguageChip::showPopup()
{
	if (opener) {
		// Later: a modal opened from inside the mouse press would take the
		// release from under the chip.
		QTimer::singleShot(0, this, [this]() {
			if (opener)
				opener();
		});
		return;
	}
	ReloadingCombo::showPopup();
}

void LanguageChip::keyPressEvent(QKeyEvent *event)
{
	if (!opener)
		return ReloadingCombo::keyPressEvent(event);
	switch (event->key()) {
	case Qt::Key_Space:
	case Qt::Key_Return:
	case Qt::Key_Enter:
	case Qt::Key_Up:
	case Qt::Key_Down:
	case Qt::Key_F4:
		showPopup();
		return;
	case Qt::Key_Tab:
	case Qt::Key_Backtab:
	case Qt::Key_Escape:
		event->ignore();
		return;
	default:
		// No type-ahead: the choice is made in the picker.
		return;
	}
}

void LanguageChip::wheelEvent(QWheelEvent *event)
{
	if (opener) {
		event->ignore(); // the dock scrolls instead
		return;
	}
	ReloadingCombo::wheelEvent(event);
}

bool LanguageChip::eventFilter(QObject *watched, QEvent *event)
{
	if (!multi || (watched != view() && watched != view()->viewport()))
		return ReloadingCombo::eventFilter(watched, event);
	auto choice = [](const QModelIndex &i) {
		return i.isValid() && (i.flags() & Qt::ItemIsEnabled) && i.data(CheckedRole).isValid();
	};
	if (event->type() == QEvent::MouseButtonRelease && watched == view()->viewport()) {
		auto *me = static_cast<QMouseEvent *>(event);
		const QModelIndex i = view()->indexAt(me->position().toPoint());
		if (choice(i)) {
			emit rowToggled(i.row());
			view()->viewport()->update();
			return true;
		}
	} else if (event->type() == QEvent::MouseButtonPress && watched == view()->viewport()) {
		// Pressed on a choice: nothing yet (it ticks on release).
		auto *me = static_cast<QMouseEvent *>(event);
		if (choice(view()->indexAt(me->position().toPoint())))
			return true;
	} else if (event->type() == QEvent::KeyPress && watched == view()) {
		auto *ke = static_cast<QKeyEvent *>(event);
		const QModelIndex i = view()->currentIndex();
		if (ke->key() == Qt::Key_Space && choice(i)) {
			emit rowToggled(i.row());
			view()->viewport()->update();
			return true;
		}
		if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) && choice(i)) {
			hidePopup(); // done choosing
			return true;
		}
	}
	return ReloadingCombo::eventFilter(watched, event);
}

QString LanguageChip::flagText() const
{
	if (!currentData(TextRole).toString().isEmpty())
		return QString();
	const QString code = currentData().toString();
	const QString flag = flags.value(code);
	return code.isEmpty() || flag.isEmpty() ? QStringLiteral("🌐") : flag;
}

QString LanguageChip::codeText() const
{
	const QString text = currentData(TextRole).toString();
	return text.isEmpty() ? currentData().toString().toUpper() : text;
}

static const int CHIP_H = CONTROL_H, CHIP_PAD = 14, CHIP_GAP = 8, CHEVRON_W = 10;

// The sentence's value in full: its flag and name, or every one of several.
int LanguageChip::valueWidth() const
{
	QFont strong = font(), big = font();
	strong.setWeight(QFont::Bold);
	scaleFont(strong, 1.1);
	scaleFont(big, 1.25);
	const QFontMetrics fm(font()), sm(strong), bm(big);
	if (sentence.several.isEmpty())
		return (sentence.flag.isEmpty() ? 0 : bm.horizontalAdvance(sentence.flag) + 6) +
		       sm.horizontalAdvance(sentence.name);
	const int comma = fm.horizontalAdvance(QStringLiteral(", "));
	int w = 0;
	for (const QPair<QString, QString> &one : sentence.several) {
		if (w > 0)
			w += comma;
		if (!one.first.isEmpty())
			w += bm.horizontalAdvance(one.first) + 6;
		w += sm.horizontalAdvance(one.second);
	}
	return w;
}

int LanguageChip::sentenceWidth(bool withLead) const
{
	const QFontMetrics fm(font());
	int w = CHIP_PAD + fm.horizontalAdvance(mark) + CHIP_GAP;
	if (withLead && !sentence.lead.isEmpty())
		w += fm.horizontalAdvance(sentence.lead) + 6;
	if (!sentence.tail.isEmpty() && sentence.several.isEmpty())
		w += 8 + fm.horizontalAdvance(sentence.tail);
	return w + valueWidth() + 2 + CHIP_GAP + CHEVRON_W + CHIP_PAD;
}

int LanguageChip::hugWidth(int room) const
{
	const int all = sentenceWidth(true);
	if (all <= room)
		return all;
	// Without the word before its value; then without the flag of a single
	// value too, which gives way before the name is cut short.
	const int bare = sentenceWidth(false);
	if (bare <= room || !sentence.several.isEmpty())
		return qMin(room, bare);
	// Then without its mark (paintEvent).
	const int named = CHIP_PAD + nameWidth() + 2 + CHIP_GAP + CHEVRON_W + CHIP_PAD;
	const int marked = named + QFontMetrics(font()).horizontalAdvance(mark) + CHIP_GAP;
	return qMin(room, marked <= room ? marked : named);
}

int LanguageChip::nameWidth() const
{
	QFont strong = font();
	// As paintSentence and paintSeveral draw it.
	if (sentence.several.isEmpty() || !sentence.lead.isEmpty()) {
		strong.setWeight(QFont::Bold);
		scaleFont(strong, 1.1);
	}
	const QFontMetrics nm(strong);
	if (sentence.several.isEmpty())
		return nm.horizontalAdvance(sentence.name);
	const int more = int(sentence.several.size()) - 1;
	return nm.horizontalAdvance(sentence.several.first().second) +
	       (more ? 8 + QFontMetrics(font()).horizontalAdvance(QStringLiteral("+%1").arg(more)) : 0);
}

int LanguageChip::severalWidth() const
{
	if (sentence.several.size() < 2)
		return 0;
	return CHIP_PAD + QFontMetrics(font()).horizontalAdvance(mark) + CHIP_GAP + nameWidth() + 2 + CHIP_GAP + CHEVRON_W + CHIP_PAD;
}

QSize LanguageChip::sizeHint() const
{
	if (sentence.hug && !sentence.name.isEmpty())
		return QSize(sentenceWidth(true), CHIP_H);
	const QFontMetrics fm(font());
	QFont big = font();
	scaleFont(big, 1.25);
	const QFontMetrics bm(big);
	int w = CHIP_PAD + fm.horizontalAdvance(mark) + CHIP_GAP + bm.horizontalAdvance(flagText());
	if (!codeText().isEmpty()) {
		QFont bold = font();
		bold.setWeight(QFont::DemiBold);
		w += (flagText().isEmpty() ? 0 : 6) + QFontMetrics(bold).horizontalAdvance(codeText());
	}
	if (!moreText().isEmpty())
		w += 6 + fm.horizontalAdvance(moreText());
	w += CHIP_GAP + CHEVRON_W + CHIP_PAD;
	return QSize(w, CHIP_H);
}

QSize LanguageChip::minimumSizeHint() const
{
	// As wide as its words: its mark and its value at least, a long value
	// cut short. In the narrowest dock that leaves a mark its place beside
	// it (NoteMark).
	if (sentence.hug && !sentence.name.isEmpty())
		return QSize(qMin(sentenceWidth(false), 126), CHIP_H);
	// Said in full, it takes the width it is given.
	return sentence.name.isEmpty() ? sizeHint() : QSize(120, CHIP_H);
}

// The tail gives way when it doesn't all fit, then the end of the name.
void LanguageChip::paintSentence(QPainter &p, const QColor &fg, int x, int end)
{
	QFont strong = font(), big = font();
	strong.setWeight(QFont::Bold);
	scaleFont(strong, 1.1);
	scaleFont(big, 1.25);
	const QFontMetrics fm(font()), sm(strong), bm(big);
	QColor ink = fg, full = fg;
	ink.setAlpha(isEnabled() ? 170 : 90);
	full.setAlpha(isEnabled() ? 255 : 110);
	Mirror mirror(p, this);
	auto put = [&](const QString &text, const QFont &f, const QColor &c, int w) {
		p.setFont(f);
		p.setPen(c);
		mirror.text(QRect(x, 0, w + 2, height()), Qt::AlignVCenter, text);
		x += w;
	};
	// The word before the value, where the chip has room for it with all
	// that follows in full.
	const int after = valueWidth() + (sentence.tail.isEmpty() ? 0 : 8 + fm.horizontalAdvance(sentence.tail));
	if (!sentence.lead.isEmpty() && x + fm.horizontalAdvance(sentence.lead) + 6 + after <= end) {
		put(sentence.lead, font(), ink, fm.horizontalAdvance(sentence.lead));
		x += 6;
	}
	// In a chip as wide as its words, the flag gives way before the name
	// is cut short.
	const int flagW = sentence.flag.isEmpty() ? 0 : bm.horizontalAdvance(sentence.flag) + 6;
	if (flagW && (!sentence.hug || x + flagW + sm.horizontalAdvance(sentence.name) <= end)) {
		put(sentence.flag, big, full, flagW - 6);
		x += 6;
	}
	const QString name = sm.elidedText(sentence.name, Qt::ElideRight, qMax(0, end - x));
	put(name, strong, full, sm.horizontalAdvance(name));
	const int tailW = fm.horizontalAdvance(sentence.tail);
	if (!sentence.tail.isEmpty() && x + 8 + tailW <= end) {
		x += 8;
		put(sentence.tail, font(), sentence.warnTail ? QColor(Theme::of(this).warn) : ink, tailW);
	}
}

void LanguageChip::paintSeveral(QPainter &p, const QColor &fg, int x, int end)
{
	QFont big = font(), strong = font();
	scaleFont(big, 1.25);
	// With a word before them, the languages are its value: in bold, as a
	// single one is.
	const bool valued = !sentence.lead.isEmpty();
	if (valued) {
		strong.setWeight(QFont::Bold);
		scaleFont(strong, 1.1);
	}
	const QFontMetrics fm(font()), bm(big), nm(strong);
	const int total = int(sentence.several.size());
	auto width = [&](int i) {
		const auto &[flag, name] = sentence.several[i];
		return (flag.isEmpty() ? 0 : bm.horizontalAdvance(flag) + 6) + nm.horizontalAdvance(name);
	};
	const QString comma = QStringLiteral(", ");
	auto more = [](int n) { return n > 0 ? QStringLiteral("+%1").arg(n) : QString(); };
	QColor ink = fg, full = fg;
	ink.setAlpha(isEnabled() ? 170 : 90);
	full.setAlpha(isEnabled() ? 240 : 110);
	Mirror mirror(p, this);
	// The word before them first, where it fits with the first of them and
	// the "+n" for the rest: it says what they are.
	if (valued) {
		const int leadW = fm.horizontalAdvance(sentence.lead);
		const int least = width(0) + (total > 1 ? 8 + fm.horizontalAdvance(more(total - 1)) : 0);
		if (x + leadW + 6 + least <= end) {
			p.setFont(font());
			p.setPen(ink);
			mirror.text(QRect(x, 0, leadW + 2, height()), Qt::AlignVCenter, sentence.lead);
			x += leadW + 6;
		}
	}
	// As many as fit with the "+n" for the rest; always the first.
	int shown = 1;
	for (int n = total; n > 1; n--) {
		int w = n < total ? 8 + fm.horizontalAdvance(more(total - n)) : 0;
		for (int i = 0; i < n; i++)
			w += width(i) + (i ? fm.horizontalAdvance(comma) : 0);
		if (w <= end - x) {
			shown = n;
			break;
		}
	}
	const QString rest = more(total - shown);
	const int restW = rest.isEmpty() ? 0 : 8 + fm.horizontalAdvance(rest);
	p.setPen(full);
	// Only the first shows, and not whole: its flag gives way before its
	// name is cut short.
	const bool bare = sentence.hug && shown == 1 && width(0) + restW > end - x;
	for (int i = 0; i < shown; i++) {
		const auto &[flag, name] = sentence.several[i];
		if (!flag.isEmpty() && !bare) {
			const int w = bm.horizontalAdvance(flag);
			p.setFont(big);
			mirror.text(QRect(x, 0, w + 2, height()), Qt::AlignVCenter, flag);
			x += w + 6;
		}
		p.setFont(strong);
		QString text = shown == 1 ? nm.elidedText(name, Qt::ElideRight, qMax(0, end - x - restW)) : name;
		const int w = nm.horizontalAdvance(text);
		mirror.text(QRect(x, 0, w + 2, height()), Qt::AlignVCenter, text);
		x += w;
		if (i + 1 < shown) {
			p.setFont(font());
			mirror.text(QRect(x, 0, fm.horizontalAdvance(comma) + 2, height()), Qt::AlignVCenter, comma);
			x += fm.horizontalAdvance(comma);
		}
	}
	if (!rest.isEmpty()) {
		p.setPen(ink);
		// "+2" reads so in every language: its sign stays in front.
		mirror.text(QRect(x + 8, 0, restW, height()), Qt::AlignVCenter | Qt::TextForceLeftToRight, rest);
	}
}

void LanguageChip::enterEvent(QEnterEvent *event)
{
	hovered = true;
	update();
	ReloadingCombo::enterEvent(event);
}

void LanguageChip::leaveEvent(QEvent *event)
{
	hovered = false;
	update();
	ReloadingCombo::leaveEvent(event);
}

void LanguageChip::paintEvent(QPaintEvent *)
{
	const Theme t = Theme::of(this);
	const QStringList rgb = t.fgRgb.split(',');
	const QColor fg(rgb.value(0).toInt(), rgb.value(1).toInt(), rgb.value(2).toInt());
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	QColor bg = fg;
	bg.setAlpha(hovered ? 26 : 13);
	QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
	p.setPen(hasFocus() ? QPen(QColor(t.brand), 2) : QPen(Qt::NoPen));
	p.setBrush(bg);
	p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
	Mirror mirror(p, this);

	QColor ink = fg;
	ink.setAlpha(isEnabled() ? 170 : 90);
	int x = CHIP_PAD;
	const QFontMetrics fm(font());
	p.setFont(font());
	p.setPen(ink);
	const int markW = fm.horizontalAdvance(mark);
	if (!sentence.name.isEmpty() && sentence.badge) {
		// The mark as a badge.
		QFont bold = font();
		bold.setWeight(QFont::Bold);
		const int badgeW = QFontMetrics(bold).horizontalAdvance(mark) + 14, badgeH = fm.height() + 4;
		const QRectF badge(8, (height() - badgeH) / 2.0, badgeW, badgeH);
		const bool lit = isEnabled() && sentence.lit;
		QColor quiet = fg;
		quiet.setAlpha(40);
		const QColor edge = lit ? QColor(t.brand) : quiet;
		if (sentence.outline) {
			p.setPen(QPen(edge, 1.5));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(badge.adjusted(0.75, 0.75, -0.75, -0.75), 5.5, 5.5);
		} else {
			p.setPen(Qt::NoPen);
			p.setBrush(edge);
			p.drawRoundedRect(badge, 6, 6);
		}
		p.setFont(bold);
		p.setPen(!lit ? ink : sentence.outline ? QColor(t.brand)
			  : QColor(t.brand).lightnessF() > 0.5 ? QColor(0x13, 0x14, 0x2b) : QColor(Qt::white));
		mirror.text(badge, Qt::AlignCenter, mark);
		x = int(badge.right()) + 10;
	} else if (!sentence.hug || sentence.name.isEmpty() ||
		   x + markW + CHIP_GAP + nameWidth() <= width() - CHIP_PAD - CHEVRON_W - CHIP_GAP) {
		mirror.text(QRect(x, 0, markW, height()), Qt::AlignVCenter, mark);
		x += markW + CHIP_GAP;
	} // else it gives way before the language's name is cut short

	auto drawChevron = [&]() {
		const int cx = width() - CHIP_PAD - CHEVRON_W;
		QPen chevron(ink, 1.6);
		chevron.setCapStyle(Qt::RoundCap);
		chevron.setJoinStyle(Qt::RoundJoin);
		p.setPen(chevron);
		p.setBrush(Qt::NoBrush);
		const qreal cy = height() / 2.0;
		const QPointF pts[3] = {{cx + 0.0, cy - 2.5}, {cx + CHEVRON_W / 2.0, cy + 2.5}, {cx + qreal(CHEVRON_W), cy - 2.5}};
		p.drawPolyline(pts, 3);
	};
	if (!sentence.name.isEmpty()) {
		const int end = width() - CHIP_PAD - CHEVRON_W - CHIP_GAP;
		if (sentence.several.isEmpty())
			paintSentence(p, fg, x, end);
		else
			paintSeveral(p, fg, x, end);
		drawChevron();
		return;
	}

	QFont big = font();
	scaleFont(big, 1.25);
	p.setFont(big);
	const int flagW = QFontMetrics(big).horizontalAdvance(flagText());
	mirror.text(QRect(x, 0, flagW, height()), Qt::AlignVCenter, flagText());
	x += flagW;

	// "+2" after the code; the code gives way first when the chip is
	// too narrow for both (a long one such as PT-BR).
	const QString plus = moreText();
	const int plusW = plus.isEmpty() ? 0 : 6 + fm.horizontalAdvance(plus);
	const int end = width() - CHIP_PAD - CHEVRON_W - CHIP_GAP;
	if (!codeText().isEmpty()) {
		QFont bold = font();
		bold.setWeight(QFont::DemiBold);
		p.setFont(bold);
		QColor strong = fg;
		strong.setAlpha(isEnabled() ? 230 : 110);
		p.setPen(strong);
		const int codeW = QFontMetrics(bold).horizontalAdvance(codeText());
		const int gap = flagText().isEmpty() ? 0 : 6;
		if (plus.isEmpty() || x + gap + codeW + plusW <= end) {
			x += gap;
			mirror.text(QRect(x, 0, codeW, height()), Qt::AlignVCenter, codeText());
			x += codeW;
		}
	}
	if (!plus.isEmpty()) {
		p.setFont(font());
		p.setPen(ink);
		x += 6;
		mirror.text(QRect(x, 0, plusW, height()), Qt::AlignVCenter | Qt::TextForceLeftToRight, plus);
	}
	// At the right edge: where it ends when the chip is its own width, and
	// still there when it is given more.
	drawChevron();
}

} // namespace ui
