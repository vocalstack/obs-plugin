#include "stream-link.hpp"

#include "mirror.hpp"
#include "spoken-choice.hpp"
#include "ui.hpp"

#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimerEvent>
#include <QToolButton>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>
#include <QtMath>

namespace ui {

// The least of an address worth saying beside its buttons.
static constexpr int ADDRESS_ROOM = 96;

LinkLine::LinkLine(QWidget *parent) : QWidget(parent)
{
	row = new QBoxLayout(QBoxLayout::LeftToRight, this);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(4);
	label = new ElidedLabel;
	label->setElideMode(Qt::ElideMiddle);
	label->setProperty("role", "muted");
	// On the buttons' baseline: their text sits 1 px low in its pill.
	label->setContentsMargins(0, 1, 0, 0);
	row->addWidget(label, 1, Qt::AlignVCenter);
	// The two together, at the right end of their line whichever it is.
	auto *h = new QHBoxLayout;
	h->setContentsMargins(0, 0, 0, 0);
	h->setSpacing(4);
	h->addStretch(1);
	row->addLayout(h);
	copy = linkButton(tr("Copy"));
	copy->setToolTip(tr("Copy the viewer link"));
	connect(copy, &QToolButton::clicked, this, [this]() {
		if (address.isEmpty())
			return;
		QGuiApplication::clipboard()->setText(address);
		flash(copy, tr("✓ Copied"));
	});
	h->addWidget(copy);
	open = linkButton(tr("Open ↗"), nullptr, "muted");
	open->setToolTip(tr("Open the viewer link in your browser"));
	open->setAccessibleName(tr("Open ↗"));
	open->setMinimumWidth(1); // its arrow alone, in a line too short for its word
	connect(open, &QToolButton::clicked, this, [this]() {
		if (!address.isEmpty())
			QDesktopServices::openUrl(QUrl(address));
	});
	h->addWidget(open);
}

// By Copy's own word, whatever it says for a moment (✓ Copied): the line
// stays as it is while it says it.
int LinkLine::foldsBelow() const
{
	return ADDRESS_ROOM + row->spacing() + buttonsWidth(tr("Open ↗"));
}

// Copy and Open side by side, Open saying `words`. By Copy's own word,
// whatever it says for a moment.
int LinkLine::buttonsWidth(const QString &words) const
{
	const int copyWide = chromeWidth(copy) + wordsWidth(copy, tr("Copy"));
	return copyWide + row->spacing() + chromeWidth(open) + wordsWidth(open, words);
}

// Open's arrow alone at the least: two words of a language whose words are
// long (Копировать, Открыть) are wider than the narrowest dock.
QSize LinkLine::minimumSizeHint() const
{
	return QSize(buttonsWidth(QStringLiteral("↗")), QWidget::minimumSizeHint().height());
}

void LinkLine::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	const QBoxLayout::Direction way = width() < foldsBelow() ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
	if (row->direction() != way)
		row->setDirection(way);
	const QString words = width() < buttonsWidth(tr("Open ↗")) ? QStringLiteral("↗") : tr("Open ↗");
	if (open->text() != words)
		open->setText(words);
}

void LinkLine::setUrl(const QString &url)
{
	address = url;
	// Without https:// it reads as an address and fits better.
	QString shown = url;
	if (shown.startsWith(QLatin1String("https://")))
		shown.remove(0, 8);
	label->setFullText(shown);
	label->setToolTip(url);
}

// An error as the API or the network words it, for a line that wraps: a
// word too long for a narrow dock's line (an address, a code) may break
// anywhere, by a zero-width space after every few of its letters. Words of
// an ordinary length are left whole.
static QString breakable(const QString &text)
{
	static constexpr int LONG_WORD = 16, PIECE = 8;
	QString out;
	int from = 0;
	while (from < text.size()) {
		int to = from;
		while (to < text.size() && !text.at(to).isSpace())
			to++;
		const QString word = text.mid(from, to - from);
		// Latin letters, figures and signs only: a sentence of a language
		// written without spaces (Thai, Japanese, Chinese) is no long word,
		// and breaks where its own writing lets it.
		bool latin = true;
		for (const QChar c : word)
			latin = latin && c.unicode() < 0x0250;
		if (word.size() <= LONG_WORD || !latin) {
			out += word;
		} else {
			for (int i = 0; i < word.size(); i++) {
				out += word.at(i);
				if ((i + 1) % PIECE == 0 && i + 1 < word.size() && !word.at(i).isHighSurrogate())
					out += QChar(0x200B);
			}
		}
		while (to < text.size() && text.at(to).isSpace())
			out += text.at(to++);
		from = to;
	}
	return out;
}

QString linkFailure(const QString &error)
{
	return LinkLines::tr("Couldn't make the viewer link: %1").arg(breakable(error).toHtmlEscaped());
}

// ---------------------------------------------------------------- pictures

namespace {

// The page's text colour, that strong (of 255).
QColor ink(const QWidget *w, int alpha)
{
	const QStringList rgb = Theme::of(w).fgRgb.split(',');
	return QColor(rgb.value(0).toInt(), rgb.value(1).toInt(), rgb.value(2).toInt(), alpha);
}

QColor brand(const QWidget *w)
{
	return QColor(Theme::of(w).brand);
}

// `draw` on a 16-unit box in the middle of `room`, `px` wide on the screen,
// with a round-ended line `line` px thick.
template <typename Draw> void picture(QPainter &p, const QRectF &room, qreal px, qreal line, const QColor &colour, Draw draw)
{
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.translate(room.center() - QPointF(px / 2, px / 2));
	p.scale(px / 16, px / 16);
	p.setPen(QPen(colour, line * 16 / px, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(Qt::NoBrush);
	draw();
	p.restore();
}

constexpr qreal PICTURE = 15, PICTURE_LINE = 1.35, QR_PICTURE = 18;

void drawLine(QPainter &p, const QRectF &room, LinkLines::Line line, bool locked, const QColor &colour)
{
	picture(p, room, PICTURE, PICTURE_LINE, colour, [&]() {
		if (locked) {
			p.drawRoundedRect(QRectF(3, 7, 10, 7.2), 1.8, 1.8);
			QPainterPath bow(QPointF(5.2, 7));
			bow.lineTo(5.2, 4.8);
			bow.arcTo(QRectF(5.2, 2, 5.6, 5.6), 180, -180);
			bow.lineTo(10.8, 7);
			p.drawPath(bow);
		} else if (line == LinkLines::Line::Broadcast) {
			// Waves going out from a dot, both ways.
			for (qreal r : {4.0, 7.2}) {
				const QRectF round(8 - r, 8 - r, 2 * r, 2 * r);
				p.drawArc(round, 135 * 16, 90 * 16);
				p.drawArc(round, -45 * 16, 90 * 16);
			}
			p.setPen(Qt::NoPen);
			p.setBrush(colour);
			p.drawEllipse(QPointF(8, 8), 1.5, 1.5);
		} else if (line == LinkLines::Line::Transcript) {
			// A speech bubble, a voice in it.
			const qreal d = 4.6;
			QPainterPath bubble(QPointF(4, 2.2));
			bubble.lineTo(12, 2.2);
			bubble.arcTo(QRectF(14.3 - d, 2.2, d, d), 90, -90);
			bubble.lineTo(14.3, 9.2);
			bubble.arcTo(QRectF(14.3 - d, 11.5 - d, d, d), 0, -90);
			bubble.lineTo(7.6, 11.5);
			bubble.lineTo(4.6, 14);
			bubble.lineTo(4.6, 11.5);
			bubble.lineTo(4, 11.5);
			bubble.arcTo(QRectF(1.7, 11.5 - d, d, d), 270, -90);
			bubble.lineTo(1.7, 4.5);
			bubble.arcTo(QRectF(1.7, 2.2, d, d), 180, -90);
			p.drawPath(bubble);
			p.drawLine(QPointF(5.4, 6.2), QPointF(5.4, 7.6));
			p.drawLine(QPointF(8, 5), QPointF(8, 8.8));
			p.drawLine(QPointF(10.6, 6.2), QPointF(10.6, 7.6));
		} else {
			// A camera.
			p.drawRoundedRect(QRectF(1.4, 3.8, 9.2, 8.6), 2, 2);
			const QPointF lens[4] = {{10.6, 7}, {14.6, 4.5}, {14.6, 11.7}, {10.6, 9.2}};
			p.drawPolyline(lens, 4);
		}
	});
}

void drawPerson(QPainter &p, const QRectF &room, const QColor &colour)
{
	picture(p, room, 13, 1.3, colour, [&]() {
		p.drawEllipse(QPointF(8, 5.1), 2.8, 2.8);
		QPainterPath body(QPointF(2.9, 14));
		body.cubicTo(2.9, 8, 13.1, 8, 13.1, 14);
		body.closeSubpath();
		p.drawPath(body);
	});
}

} // namespace

// ---------------------------------------------------------------- the round button

GlyphButton::GlyphButton(Glyph g, QWidget *parent) : QAbstractButton(parent), shown(g)
{
	setFixedSize(sizeHint());
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::StrongFocus);
	setAttribute(Qt::WA_Hover);
}

void GlyphButton::setGlyph(Glyph g)
{
	if (g == shown)
		return;
	shown = g;
	update();
}

void GlyphButton::setFaint(bool now)
{
	if (now == faint)
		return;
	faint = now;
	update();
}

void GlyphButton::enterEvent(QEnterEvent *event)
{
	QAbstractButton::enterEvent(event);
	hovered = true;
	update();
}

void GlyphButton::leaveEvent(QEvent *event)
{
	QAbstractButton::leaveEvent(event);
	hovered = false;
	update();
}

void GlyphButton::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF all(rect());
	const bool over = isEnabled() && hovered;
	if (over || isDown()) {
		p.setPen(Qt::NoPen);
		p.setBrush(ink(this, isDown() ? 36 : 26));
		p.drawEllipse(all);
	}
	if (hasFocus()) {
		p.setPen(QPen(brand(this), 2));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(all.adjusted(1, 1, -1, -1));
	}
	const bool there = shown == Glyph::QrThere;
	const QColor colour = !isEnabled()	     ? ink(this, shown == Glyph::Copy ? 45 : 60)
			      : faint		     ? ink(this, over ? 110 : 45)
			      : shown == Glyph::Copy ? ink(this, over ? 230 : 170)
						     : brand(this);
	const bool qr = shown == Glyph::QrAdd || there;
	picture(p, all, qr ? QR_PICTURE : PICTURE, PICTURE_LINE, colour, [&]() {
		if (shown == Glyph::Copy) {
			// A clipboard: the board, open at its top, and the clip.
			const qreal d = 3.8;
			QPainterPath board(QPointF(5.4, 3));
			board.lineTo(4.9, 3);
			board.arcTo(QRectF(3, 3, d, d), 90, 90);
			board.lineTo(3, 12.8);
			board.arcTo(QRectF(3, 14.7 - d, d, d), 180, 90);
			board.lineTo(11.1, 14.7);
			board.arcTo(QRectF(13 - d, 14.7 - d, d, d), 270, 90);
			board.lineTo(13, 4.9);
			board.arcTo(QRectF(13 - d, 3, d, d), 0, 90);
			board.lineTo(10.6, 3);
			p.drawPath(board);
			p.drawRoundedRect(QRectF(5.4, 1.4, 5.2, 3.1), 1.2, 1.2);
		} else if (shown == Glyph::Plus) {
			p.drawLine(QPointF(8, 3), QPointF(8, 13));
			p.drawLine(QPointF(3, 8), QPointF(13, 8));
		} else if (shown == Glyph::Tick) {
			const QPointF tick[3] = {{3.2, 8.6}, {6.5, 11.8}, {12.8, 4.8}};
			p.drawPolyline(tick, 3);
		} else {
			// The three corners of a QR code; at the fourth, what it is.
			for (const QPointF &at : {QPointF(1, 1), QPointF(9.4, 1), QPointF(1, 9.4)}) {
				p.drawRoundedRect(QRectF(at, QSizeF(5.6, 5.6)), 1.1, 1.1);
				p.fillRect(QRectF(at + QPointF(1.9, 1.9), QSizeF(1.8, 1.8)), colour);
			}
			if (there) {
				const QPointF tick[3] = {{9.5, 12.4}, {11.4, 14.3}, {15, 10}};
				p.drawPolyline(tick, 3);
			} else {
				p.drawLine(QPointF(12.2, 9.6), QPointF(12.2, 14.8));
				p.drawLine(QPointF(9.6, 12.2), QPointF(14.8, 12.2));
			}
		}
	});
}

// ---------------------------------------------------------------- the words

QString shortAddress(const QString &address, const QFontMetricsF &font, qreal room)
{
	auto fits = [&](const QString &words) { return font.horizontalAdvance(words) <= room; };
	const int slash = int(address.indexOf(QLatin1Char('/')));
	if (fits(address) || slash < 0)
		return address;
	const QString host = address.left(slash), code = address.mid(slash + 1);
	const QString cut = QStringLiteral("…/") + code;
	for (int n = slash - 1; n >= 3; n--) {
		QString start = host.left(n);
		while (start.endsWith(QLatin1Char('.')))
			start.chop(1);
		if (fits(start + cut))
			return start + cut;
	}
	if (fits(cut))
		return cut;
	if (fits(code))
		return code;
	int from = 1;
	while (from < code.size() - 1 && !fits(QStringLiteral("…") + code.mid(from)))
		from++;
	return QStringLiteral("…") + code.mid(from);
}

// Beside the words, for the ring the keyboard's focus draws round them.
static constexpr int WORDS_EDGE = 3;

LinkWords::LinkWords(QWidget *parent) : QAbstractButton(parent)
{
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::StrongFocus);
	setAttribute(Qt::WA_Hover);
}

void LinkWords::say(const QString &words, const QFont &with)
{
	letters = with;
	setText(words);
	update();
}

void LinkWords::enterEvent(QEnterEvent *event)
{
	QAbstractButton::enterEvent(event);
	hovered = true;
	update();
}

void LinkWords::leaveEvent(QEvent *event)
{
	QAbstractButton::leaveEvent(event);
	hovered = false;
	update();
}

void LinkWords::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	QColor colour = brand(this);
	if (hovered)
		colour = Theme::of(this).dark ? QColor(0x85, 0xb4, 0xe0) : QColor(0x1f, 0x4e, 0x7a);
	if (hasFocus()) {
		QColor ring = brand(this);
		ring.setAlpha(160);
		p.setPen(QPen(ring, 1));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
	}
	QFont f = letters;
	f.setUnderline(hovered);
	p.setFont(f);
	p.setPen(colour);
	// An address reads left to right in every language.
	if (text().contains(QLatin1Char('/')))
		p.setLayoutDirection(Qt::LeftToRight);
	p.drawText(QRectF(rect()).adjusted(WORDS_EDGE, 0, -WORDS_EDGE, 0), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, text());
}

// ---------------------------------------------------------------- the lines

// A line's height; where its words start (the rows' names do too: 18 of
// picture and 8); between the names and the addresses; and the bar that stands
// for a code.
static constexpr int LINE = 28, WORDS_AT = 26, NAMES_GAP = 12, ADDRESS_LEAST = 120, BAR_LEAST = 32, BAR_MOST = 56, BAR_GAP = 2;
// A tick for a moment; a link being made breathes at this pace.
static constexpr int TICK_MS = 1600, PULSE_MS = 900;

static QString bare(const QString &url)
{
	const int at = int(url.indexOf(QLatin1String("://")));
	return at < 0 ? url : url.mid(at + 3);
}

LinkLines::LinkLines(const QList<Line> &lines, QWidget *parent) : QWidget(parent)
{
	QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	setSizePolicy(policy);
	for (Line line : lines) {
		Row r;
		r.line = line;
		r.name = line == Line::Broadcast ? tr("Broadcast", "beside its address") : line == Line::Transcript ? tr("Transcript", "beside its address") : tr("Video");
		r.host = line == Line::Broadcast    ? QStringLiteral("live.vocalstack.com")
			 : line == Line::Transcript ? QStringLiteral("share.vocalstack.com")
						    : QStringLiteral("video.vocalstack.com");
		r.mark = new NoteMark(this);
		r.mark->hide();
		r.words = new LinkWords(this);
		r.words->hide();
		r.button = new GlyphButton(GlyphButton::Glyph::Copy, this);
		connect(r.words, &QAbstractButton::clicked, this, [this, line]() {
			const State now = state(line);
			if (now.is == State::Failed)
				emit make(line);
			else if (!now.url.isEmpty())
				QDesktopServices::openUrl(QUrl(now.url));
		});
		connect(r.button, &QAbstractButton::clicked, this, [this, line]() {
			const State now = state(line);
			if (now.canMake)
				emit make(line);
			else if (now.is == State::There)
				copy(line);
			else if (now.is == State::Off)
				emit wanted(line);
			else
				say(line);
		});
		rows << r;
	}
	for (Row &r : rows)
		show(r);
}

void LinkLines::setAudience(LinkAudience *widget)
{
	audience = widget;
	audience->setParent(this);
	audience->show();
	// Its count comes, goes and grows.
	connect(audience, &LinkAudience::asksRoom, this, [this]() { place(); });
	place();
}

int LinkLines::roomFor(Line line) const
{
	const int beside = audience && line == Line::Broadcast ? audience->width() : 0;
	return qMax(0, width() - wordsAt - LINE - beside);
}

LinkLines::Row *LinkLines::row(Line line)
{
	for (Row &r : rows)
		if (r.line == line)
			return &r;
	return nullptr;
}

LinkLines::State LinkLines::state(Line line) const
{
	for (const Row &r : rows)
		if (r.line == line)
			return r.state;
	return State();
}

void LinkLines::setHost(Line line, const QString &host)
{
	Row *r = row(line);
	if (!r || host.isEmpty() || r->host == host)
		return;
	r->host = host;
	place();
}

void LinkLines::setState(Line line, const State &s)
{
	Row *r = row(line);
	if (!r)
		return;
	const State &was = r->state;
	if (was.is == s.is && was.url == s.url && was.why == s.why && was.canMake == s.canMake && was.locked == s.locked)
		return;
	if (was.url != s.url)
		r->copied = false;
	r->state = s;
	if (bubble)
		bubble->close(); // it says what no longer holds
	show(*r);
}

void LinkLines::say(Line line)
{
	const Row *r = row(line);
	const bool empty = r && (r->state.is == State::None || (r->state.is == State::NotYet && !r->state.canMake));
	if (!empty || r->state.why.isEmpty())
		return;
	if (bubble)
		bubble->close();
	bubble = say_beside(this, r->button->geometry(), r->state.why.toHtmlEscaped());
}

// A click on a line with no address yet, anywhere along it, is answered as
// its button's is.
void LinkLines::mousePressEvent(QMouseEvent *event)
{
	event->setAccepted(event->button() == Qt::LeftButton);
}

void LinkLines::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
		const Row &r = rows.at(qBound(0, int(event->position().y()) / LINE, int(rows.size()) - 1));
		if (r.state.is == State::Off)
			emit wanted(r.line);
		else
			say(r.line);
	}
}

void LinkLines::copy(Line line)
{
	Row *r = row(line);
	if (!r || r->state.url.isEmpty())
		return;
	QGuiApplication::clipboard()->setText(r->state.url);
	for (Row &other : rows) {
		other.copied = &other == r;
		show(other);
	}
	tick.start(TICK_MS, this);
}

// A line's parts, as its state has them.
void LinkLines::show(Row &r)
{
	const State &s = r.state;
	const bool there = s.is == State::There, failed = s.is == State::Failed;
	using Glyph = GlyphButton::Glyph;
	r.button->setGlyph(r.copied && there ? Glyph::Tick : s.canMake ? Glyph::Plus : Glyph::Copy);
	const bool answers = !there && !s.canMake && (s.is == State::Off || !s.why.isEmpty());
	r.button->setEnabled(there || s.canMake || answers);
	r.button->setFaint(answers);
	r.button->setAccessibleDescription(answers ? s.why : QString());
	r.button->setVisible(!failed);
	r.button->setAccessibleName(r.name + QStringLiteral(": ") + (r.copied && there ? tr("✓ Copied") : tr("Copy link")));
	r.mark->setNote(failed ? s.why : QString(), true);
	const QString named_ = s.locked ? tr("Private · %1").arg(bare(s.url)) : bare(s.url);
	if (there) {
		r.button->setToolTip(tr("Copy the viewer link") + QLatin1Char('\n') + s.url);
		r.words->setToolTip(tr("Open the viewer link in your browser") + QLatin1Char('\n') + s.url);
		r.words->setAccessibleName(r.name + QStringLiteral(": ") + named_);
	} else {
		r.button->setToolTip(!s.canMake			  ? s.why
				     : r.line == Line::Transcript ? tr("Copy a link anyone can read the transcript with")
								  : tr("Copy link"));
		r.words->setToolTip(QString());
		r.words->setAccessibleName(tr("Try again"));
	}
	r.words->setVisible(there || failed);
	bool making = false;
	for (const Row &each : rows)
		making = making || each.state.is == State::Making;
	if (making && !pulse.isActive()) {
		pulsing.start();
		if (!still())
			pulse.start(33, this);
	} else if (!making) {
		pulse.stop();
	}
	place();
}

QSize LinkLines::sizeHint() const
{
	return QSize(WORDS_AT + 160 + LINE, LINE * int(rows.size()));
}

QSize LinkLines::minimumSizeHint() const
{
	return QSize(WORDS_AT + BAR_LEAST + LINE, LINE * int(rows.size()));
}

// Whether the names show, and where every part is: by the width and the
// language alone, whatever the state.
void LinkLines::place()
{
	const QFontMetricsF font(this->font());
	// Smaller letters, for words too long for a narrow dock's line.
	QFont less = this->font();
	scaleFont(less, 0.85);
	const QFontMetricsF small(less);
	qreal names = 0;
	for (const Row &r : rows)
		names = qMax(names, font.horizontalAdvance(r.name));
	const int withNames = WORDS_AT + qCeil(names) + NAMES_GAP;
	named = width() >= withNames + font.horizontalAdvance(QStringLiteral("video.vocalstack.com/000000000000")) + LINE;
	wordsAt = named ? withNames : WORDS_AT;
	const bool mirrored = layoutDirection() == Qt::RightToLeft;
	auto put = [&](QWidget *w, int x, int y, int wide, int high) {
		w->setGeometry(mirrored ? width() - x - wide : x, y, wide, high);
	};
	for (int i = 0; i < rows.size(); i++) {
		Row &r = rows[i];
		const int top = i * LINE;
		put(r.button, width() - LINE, top, LINE, LINE);
		if (audience && r.line == Line::Broadcast) {
			// The count only where the address keeps most of itself.
			audience->setNarrow(width() - wordsAt - LINE - audience->fullWidth() < ADDRESS_LEAST);
			const int wide = audience->sizeHint().width();
			put(audience, width() - LINE - wide, top, wide, LINE);
		}
		const int room = roomFor(r.line);
		int x = wordsAt;
		QString words;
		int space = room;
		if (r.state.is == State::Failed) {
			// With nothing to copy, its line is theirs to the end.
			const QSize mark = r.mark->sizeHint();
			put(r.mark, x - 1, top + (LINE - mark.height()) / 2, mark.width(), mark.height());
			x += mark.width() + 4;
			space = width() - x;
			words = tr("Try again");
		} else {
			words = shortAddress(bare(r.state.url), font, room);
		}
		// Whole in the page's letters, else in the smaller ones, else cut.
		const bool code = words.startsWith(QStringLiteral("…")) && !words.startsWith(QStringLiteral("…/"));
		const bool shrink = code || font.horizontalAdvance(words) > space;
		if (shrink)
			words = r.state.is == State::Failed ? small.elidedText(words, Qt::ElideRight, space) : shortAddress(bare(r.state.url), small, room);
		r.words->say(words, shrink ? less : this->font());
		const int wide = qCeil((shrink ? small : font).horizontalAdvance(words)) + 2 * WORDS_EDGE;
		put(r.words, x - WORDS_EDGE, top + 3, wide, LINE - 6);
	}
	update();
}

// On hover over a line, beside its address and its button: which link it is,
// where no name says so; that it is private; and why there is none.
bool LinkLines::event(QEvent *event)
{
	if (event->type() == QEvent::ToolTip) {
		const auto *help = static_cast<QHelpEvent *>(event);
		const Row &r = rows.at(qBound(0, help->pos().y() / LINE, int(rows.size()) - 1));
		QStringList says;
		if (!named)
			says << r.name;
		if (r.state.locked)
			says << tr("Private · %1").arg(bare(r.state.url));
		if ((r.state.is == State::None || r.state.is == State::Off || r.state.is == State::NotYet) && !r.state.why.isEmpty())
			says << r.state.why;
		if (says.isEmpty())
			QToolTip::hideText();
		else
			QToolTip::showText(help->globalPos(), says.join(QLatin1Char('\n')), this);
		return true;
	}
	return QWidget::event(event);
}

void LinkLines::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	place();
}

void LinkLines::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange || event->type() == QEvent::LayoutDirectionChange)
		place();
}

void LinkLines::timerEvent(QTimerEvent *event)
{
	if (event->timerId() == tick.timerId()) {
		tick.stop();
		for (Row &r : rows) {
			r.copied = false;
			show(r);
		}
	} else if (event->timerId() == pulse.timerId()) {
		update();
	} else {
		QWidget::timerEvent(event);
	}
}

// The pictures, the names, and what stands for an address there is none of
// yet.
void LinkLines::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	Mirror mirror(p, this);
	const QFontMetricsF font(this->font());
	for (int i = 0; i < rows.size(); i++) {
		const Row &r = rows.at(i);
		const qreal top = i * LINE;
		const bool none = r.state.is == State::None || r.state.is == State::Off;
		mirror.upright(QRectF(0, top, 18, LINE), [&](const QRectF &box) { drawLine(p, box, r.line, r.state.locked, ink(this, none ? 80 : 170)); });
		if (named) {
			p.setPen(ink(this, none ? 80 : 200));
			mirror.text(QRectF(WORDS_AT, top, wordsAt - WORDS_AT, LINE), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, r.name);
		}
		if (r.state.is == State::There || r.state.is == State::Failed)
			continue;
		// The start of the address, and a bar for its code: as much of
		// each as the width gives, whatever the state.
		const qreal room = roomFor(r.line);
		const QString whole = r.host + QLatin1Char('/');
		QString start = whole;
		for (int n = int(r.host.size()) - 1; n >= 2 && font.horizontalAdvance(start) + BAR_GAP + BAR_LEAST > room; n--) {
			QString cut = r.host.left(n);
			while (cut.endsWith(QLatin1Char('.')))
				cut.chop(1);
			start = cut + QStringLiteral("…/");
		}
		const qreal wide = font.horizontalAdvance(start);
		const qreal bar = qBound(qreal(BAR_LEAST), room - wide - BAR_GAP, qreal(BAR_MOST));
		mirror.upright(QRectF(wordsAt, top, wide + BAR_GAP + bar, LINE), [&](const QRectF &box) {
			p.save();
			p.setLayoutDirection(Qt::LeftToRight);
			p.setPen(none ? ink(this, 80) : QColor(Theme::of(this).muted));
			p.drawText(box, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, start);
			QColor fill = ink(this, none ? 22 : 40);
			if (r.state.is == State::Making) {
				fill = brand(this);
				const qreal wave = pulse.isActive() ? 0.7 - 0.3 * qCos(2 * M_PI * (pulsing.elapsed() % PULSE_MS) / PULSE_MS) : 0.75;
				fill.setAlphaF(float(wave));
			}
			p.setPen(Qt::NoPen);
			p.setBrush(fill);
			p.drawRoundedRect(QRectF(box.left() + wide + BAR_GAP, box.center().y() - 4, bar, 8), 4, 4);
			p.restore();
		});
	}
}

// ---------------------------------------------------------------- who has it open, and its QR code

static constexpr int PERSON = 13, PERSON_GAP = 3, QR_GAP = 2;

LinkAudience::LinkAudience(QWidget *parent) : QWidget(parent)
{
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	button = new GlyphButton(GlyphButton::Glyph::QrAdd, this);
	connect(button, &QAbstractButton::clicked, this, [this]() {
		if (qr == Qr::InScene)
			emit removeQr();
		else if (qr == Qr::None)
			emit wantsBroadcast();
		else
			emit addQr();
	});
	showQr();
}

QString LinkAudience::count() const
{
	return viewers < 0 ? QString() : QLocale().toString(viewers);
}

int LinkAudience::countWidth() const
{
	const QFontMetricsF font(this->font());
	return qCeil(qMax(font.horizontalAdvance(QStringLiteral("000")), font.horizontalAdvance(count())));
}

int LinkAudience::fullWidth() const
{
	return viewers < 0 ? leastWidth() : PERSON + PERSON_GAP + countWidth() + QR_GAP + button->width();
}

int LinkAudience::leastWidth() const
{
	return button->width();
}

QSize LinkAudience::sizeHint() const
{
	return QSize(narrow ? leastWidth() : fullWidth(), button->height());
}

void LinkAudience::setNarrow(bool now)
{
	if (now == narrow)
		return;
	narrow = now;
	update();
}

void LinkAudience::setViewers(int n)
{
	if (n == viewers)
		return;
	viewers = n;
	// A count needs no plural this way.
	setAccessibleName(n < 0 ? QString() : tr("%1 on the link now").arg(n));
	setToolTip(n < 0 ? QString() : tr("How many people have the viewer link open now"));
	updateGeometry();
	emit asksRoom();
	update();
}

void LinkAudience::setQr(Qr now)
{
	if (now == qr)
		return;
	qr = now;
	showQr();
}

void LinkAudience::setProgram(bool studio, bool air)
{
	if (studio == toProgram && air == onAir)
		return;
	toProgram = studio;
	onAir = air;
	showQr();
}

// The QR code's button, and what it says on hover. In Studio mode the code
// goes on the Program scene, and is on air at once or not.
void LinkAudience::showQr()
{
	const QString add = toProgram ? tr("Add QR code to Program") : tr("Add QR code to scene");
	button->setGlyph(qr == Qr::InScene ? GlyphButton::Glyph::QrThere : GlyphButton::Glyph::QrAdd);
	button->setFaint(qr == Qr::None);
	button->setAccessibleName(qr == Qr::InScene ? tr("Remove QR code from scene") : add);
	button->setToolTip(qr == Qr::InScene ? tr("Remove QR code from scene")
			   : qr == Qr::None  ? tr("A broadcast gives your captions one link that never changes.")
			   : !toProgram	     ? tr("Add the VocalStack Broadcast Link source to this scene: a QR code "
						  "viewers scan to open the viewer link")
			   : onAir	     ? add + QLatin1Char('\n') + tr("Goes on air right away")
					     : add + QLatin1Char('\n') + tr("Adds to the Program scene"));
}

void LinkAudience::sayNoScene()
{
	QToolTip::showText(button->mapToGlobal(QPoint(0, button->height() - 12)), tr("No scene to add it to"), button, QRect(), 2500);
}

void LinkAudience::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	const int x = width() - button->width();
	button->move(layoutDirection() == Qt::RightToLeft ? 0 : x, (height() - button->height()) / 2);
}

void LinkAudience::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
		updateGeometry();
}

void LinkAudience::paintEvent(QPaintEvent *)
{
	if (viewers < 0 || narrow)
		return;
	QPainter p(this);
	Mirror mirror(p, this);
	const QString words = count();
	const qreal wide = QFontMetricsF(font()).horizontalAdvance(words);
	const qreal right = width() - button->width() - QR_GAP;
	p.setPen(ink(this, 200));
	mirror.text(QRectF(right - wide - 1, 0, wide + 2, height()), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, words);
	drawPerson(p, QRectF(right - wide - PERSON_GAP - PERSON, 0, PERSON, height()), ink(this, 170));
}

} // namespace ui
