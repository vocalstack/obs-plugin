#include "start-panel.hpp"

#include "mirror.hpp"
#include "translator.hpp"
#include "ui.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QToolButton>
#include <QVariantAnimation>
#include <QVBoxLayout>

using startview::Phase;
using startview::Stage;

namespace {

QColor rgba(const QString &rgb, int alpha)
{
	const QStringList c = rgb.split(',');
	return QColor(c.value(0).toInt(), c.value(1).toInt(), c.value(2).toInt(), alpha);
}

// A tone's colour, as "r,g,b", in the theme: the row's tint, its dot.
QString toneRgb(const ui::Theme &t, const QString &tone)
{
	if (tone == "live")
		return t.liveRgb;
	if (tone == "warn")
		return t.warnRgb;
	if (tone == "error")
		return t.errorRgb;
	if (tone == "brand")
		return t.brandRgb;
	return t.fgRgb;
}

} // namespace

// The row wherever it is not the button: a filled well, the button's shape,
// without a border: the field fill at rest (waiting, stopping), a tint of
// its tone while running.
class StartPanel::Well : public QFrame {
public:
	explicit Well(QWidget *parent) : QFrame(parent) { setFixedHeight(ui::CONTROL_H); }
	// `loud`: a fuller tint, for a warning that must be seen at a glance.
	void setTone(const QString &t, bool loud = false)
	{
		if (t == tone && loud == strong)
			return;
		tone = t;
		strong = loud;
		update();
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		const ui::Theme t = ui::Theme::of(this);
		const bool quiet = tone == "neutral" || tone == "brand";
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		const int tint = strong ? (t.dark ? 72 : 52) : (t.dark ? 34 : 24);
		p.setBrush(quiet ? rgba(t.fgRgb, t.dark ? 13 : 10) : rgba(toneRgb(t, tone), tint));
		const QRectF r = rect();
		p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
	}

private:
	QString tone = QStringLiteral("brand");
	bool strong = false;
};

// "Start with stream or recording", as a small switch and its words, at
// text size: a setting of the row under it, not a control of the page's
// weight. Where the dock is too narrow for the words they are `brief`
// ("Start with OBS"), so they never set the dock's width; the tooltip says
// the rest either way.
class StartPanel::ModeSwitch : public QAbstractButton {
public:
	ModeSwitch(const QString &words, const QString &fewer, QWidget *parent)
		: QAbstractButton(parent),
		  brief(fewer)
	{
		setText(words);
		setCheckable(true);
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::TabFocus);
		setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
	}
	QSize sizeHint() const override { return QSize(widthOf(text()), HEIGHT); }
	QSize minimumSizeHint() const override { return QSize(widthOf(brief), HEIGHT); }
	static constexpr int HEIGHT = 20, TRACK_W = 26, TRACK_H = 16, GAP = 8;

protected:
	void enterEvent(QEnterEvent *) override
	{
		hovered = true;
		update();
	}
	void leaveEvent(QEvent *) override
	{
		hovered = false;
		update();
	}
	void paintEvent(QPaintEvent *) override
	{
		const ui::Theme t = ui::Theme::of(this);
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		ui::Mirror mirror(p, this);
		// The switch and its words end at the right edge, whichever words fit.
		const QString &words = width() >= widthOf(text()) ? text() : brief;
		const int left = qMax(0, width() - widthOf(words));
		const QRectF track(left + 0.5, (height() - TRACK_H) / 2.0, TRACK_W, TRACK_H);
		const qreal r = TRACK_H / 2.0;
		// On: the chosen blue of the page's switches; off, a grey track.
		QColor on(t.dark ? QStringLiteral("#6aaee6") : t.primary);
		QColor off = rgba(t.fgRgb, hovered ? (t.dark ? 80 : 70) : (t.dark ? 56 : 46));
		p.setPen(Qt::NoPen);
		p.setBrush(isChecked() ? on : off);
		p.drawRoundedRect(track, r, r);
		if (hasFocus()) {
			p.setPen(QPen(rgba(t.brandRgb, 210), 2));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(track.adjusted(-1.5, -1.5, 1.5, 1.5), r + 1.5, r + 1.5);
			p.setPen(Qt::NoPen);
		}
		const qreal d = TRACK_H - 4;
		const qreal x = isChecked() ? track.right() - 2 - d : track.left() + 2;
		p.setBrush(Qt::white);
		p.drawEllipse(QRectF(x, track.top() + 2, d, d));
		// The words: muted, the text colour under the pointer.
		p.setPen(hovered ? palette().text().color() : QColor(t.muted));
		p.setFont(font());
		mirror.text(QRectF(left + TRACK_W + GAP, 0, width() - left - TRACK_W - GAP, height()),
			    Qt::AlignVCenter | Qt::AlignLeft, words);
	}

private:
	int widthOf(const QString &words) const { return TRACK_W + GAP + fontMetrics().horizontalAdvance(words) + 4; }
	QString brief;
	bool hovered = false;
};

// The capsule's mark, in the tone's colour: a dot; animated, a ring breathes
// out of it (waiting for OBS, live); spinning, an arc turns (stopping).
class StartPanel::Beacon : public QWidget {
public:
	explicit Beacon(QWidget *parent) : QWidget(parent), pulse(new QVariantAnimation(this))
	{
		setFixedSize(18, 18);
		pulse->setStartValue(0.0);
		pulse->setEndValue(1.0);
		pulse->setDuration(1800);
		pulse->setLoopCount(-1);
		connect(pulse, &QVariantAnimation::valueChanged, this, [this]() { update(); });
	}
	enum class Mark { Dot, Pulse, Spin };
	void set(const QString &t, Mark m)
	{
		if (t == tone && m == mark)
			return;
		tone = t;
		mark = m;
		pulse->stop();
		pulse->setDuration(mark == Mark::Spin ? 900 : 1800);
		sync();
		update();
	}

protected:
	void showEvent(QShowEvent *) override { sync(); }
	void hideEvent(QHideEvent *) override { pulse->stop(); }
	void paintEvent(QPaintEvent *) override
	{
		const ui::Theme t = ui::Theme::of(this);
		const QString rgb = toneRgb(t, tone);
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const QPointF c = QRectF(rect()).center();
		const qreal k0 = pulse->state() == QAbstractAnimation::Running ? pulse->currentValue().toReal() : 0;
		if (mark == Mark::Spin) {
			// A faint track and a quarter-and-a-bit turning on it, as wide as the dot's halo.
			const QRectF ring(c.x() - 6, c.y() - 6, 12, 12);
			p.setBrush(Qt::NoBrush);
			p.setPen(QPen(rgba(rgb, 50), 2));
			p.drawEllipse(ring);
			QPen arc(rgba(rgb, 230), 2);
			arc.setCapStyle(Qt::RoundCap);
			p.setPen(arc);
			p.drawArc(ring, int(-k0 * 360 * 16), 110 * 16);
			return;
		}
		p.setPen(Qt::NoPen);
		if (mark == Mark::Pulse && pulse->state() == QAbstractAnimation::Running) {
			// Out and fading for the first two thirds, then a rest.
			const qreal k = qMin(1.0, k0 / 0.66);
			const qreal ring = 4 + 5 * k;
			p.setBrush(rgba(rgb, int(110 * (1 - k))));
			p.drawEllipse(c, ring, ring);
		} else if (mark == Mark::Dot) {
			// Still: a soft halo, so the dot keeps its size.
			p.setBrush(rgba(rgb, 40));
			p.drawEllipse(c, 7, 7);
		}
		p.setBrush(rgba(rgb, 255));
		p.drawEllipse(c, 4, 4);
	}

private:
	void sync()
	{
		if (mark != Mark::Dot && isVisible()) {
			if (pulse->state() != QAbstractAnimation::Running)
				pulse->start();
		} else {
			pulse->stop();
		}
	}
	QVariantAnimation *pulse;
	QString tone = QStringLiteral("brand");
	Mark mark = Mark::Dot;
};

StartPanel::StartPanel(QWidget *parent) : QWidget(parent)
{
	auto *v = new QVBoxLayout(this);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(0);

	// The row: Start, or the well.
	startButton = new QPushButton(tr("Start captions"));
	startButton->setProperty("role", "primary");
	startButton->setCursor(Qt::PointingHandCursor);
	connect(startButton, &QPushButton::clicked, this, &StartPanel::startClicked);
	v->addWidget(startButton);

	well = new Well(this);
	auto *wh = new QHBoxLayout(well);
	wh->setContentsMargins(12, 0, 6, 0);
	wh->setSpacing(8);
	beacon = new Beacon(well);
	title = new QLabel(well);
	title->setProperty("role", "pilltitle");
	title->setMinimumWidth(1); // fitTitle says it shorter, rather than widen the dock
	clockLabel = new QLabel(well);
	clockLabel->setProperty("role", "pillclock");
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
	QFont clockFont = clockLabel->font();
	clockFont.setFeature(QFont::Tag("tnum"), 1);
	clockLabel->setFont(clockFont);
#endif
	// Waiting: Start now, as a link (text, not a second button). Running:
	// Stop, the one solid button in the well.
	startNow = ui::linkButton(tr("Start now"), well);
	startNow->setToolTip(tr("Start captions without waiting for OBS"));
	// Starting by hand is choosing manual: Start with stream or recording is
	// turned off, so OBS stopping doesn't end what was started here (Alex,
	// 2026-12-07).
	connect(startNow, &QToolButton::clicked, this, [this]() {
		if (following) {
			following = false;
			refresh();
			emit followChanged(false);
		}
		emit startClicked();
	});
	// Its word gives way in a dock too narrow for it: a language's word for
	// Stop may be twice as long as the English one, and the square says it.
	stopButton = new ui::FitButton({QStringLiteral("■  ") + tr("Stop"), QStringLiteral("■")}, well);
	stopButton->setProperty("role", "pillstop");
	stopButton->setCursor(Qt::PointingHandCursor);
	stopButton->setToolTip(tr("Stop captions"));
	connect(stopButton, &QPushButton::clicked, this, &StartPanel::stopClicked);
	wh->addWidget(beacon, 0, Qt::AlignVCenter);
	wh->addWidget(title, 0, Qt::AlignVCenter);
	wh->addWidget(clockLabel, 0, Qt::AlignVCenter);
	wh->addStretch(1);
	wh->addWidget(startNow, 0, Qt::AlignVCenter);
	wh->addWidget(stopButton, 0, Qt::AlignVCenter);
	well->installEventFilter(this);
	v->addWidget(well);

	// Above the row, at its top right and at text size: how it starts. Both
	// of OBS's outputs are named, as either one starts it; in a narrow dock,
	// OBS alone.
	mode = new ModeSwitch(tr("Start with stream or recording"), tr("Start with OBS"), this);
	mode->setToolTip(tr("Starts and stops captions when OBS starts and stops streaming or recording"));
	mode->setChecked(true);
	connect(mode, &QAbstractButton::clicked, this, [this](bool on) {
		if (on == following)
			return;
		following = on;
		refresh();
		emit followChanged(on);
	});
	modeRow = new QWidget(this);
	auto *mh = new QHBoxLayout(modeRow);
	// 16 px under it: clear of the row, so a click meant for one never lands on the other.
	mh->setContentsMargins(0, 0, 0, 16);
	mh->addStretch(1);
	mh->addWidget(mode);
	v->insertWidget(0, modeRow);

	// Under it, the dock's notes: 8 px below, and nothing at all (no gap)
	// while none shows.
	notesBox = new QWidget(this);
	notes = new QVBoxLayout(notesBox);
	notes->setContentsMargins(2, 8, 2, 0);
	notes->setSpacing(8);
	notesBox->hide();
	v->addWidget(notesBox);

	refresh();
}

void StartPanel::setFollow(bool on)
{
	following = on;
	refresh();
}

void StartPanel::setFollowOffered(bool on)
{
	if (offered == on)
		return;
	offered = on;
	modeRow->setVisible(on);
}

void StartPanel::setPhase(Phase p)
{
	if (p == Phase::Idle || p == Phase::Starting)
		secs = -1;
	phase = p;
	refresh();
}

void StartPanel::setObsBusy(bool on)
{
	obsBusy = on;
	refresh();
}

void StartPanel::setBlocked(bool on, const QString &why)
{
	blocked = on;
	blockedWhy = why;
	refresh();
}

void StartPanel::setLive(const char *lvl, long long s)
{
	level = QString::fromLatin1(lvl);
	secs = s;
	refresh();
}

void StartPanel::setAlert(const char *tone)
{
	if (alert == QLatin1String(tone))
		return;
	alert = QString::fromLatin1(tone);
	refresh();
}

void StartPanel::addNote(QWidget *w)
{
	notes->addWidget(w);
	w->installEventFilter(this);
	syncNotes();
}

bool StartPanel::eventFilter(QObject *o, QEvent *e)
{
	if (o == well && e->type() == QEvent::Resize) {
		fitTitle();
		return false;
	}
	if (e->type() == QEvent::ShowToParent || e->type() == QEvent::HideToParent)
		syncNotes();
	return QWidget::eventFilter(o, e);
}

void StartPanel::syncNotes()
{
	bool any = false;
	for (int i = 0; i < notes->count(); i++)
		if (QWidget *w = notes->itemAt(i)->widget(); w && !w->isHidden())
			any = true;
	notesBox->setVisible(any);
}

// `tint`: a colour over the tone's own ("warn", "error"), which leaves the
// tone's weight and spacing as they are; empty for none.
static void setRoleTone(QWidget *w, const char *role, const QString &tone, const QString &tint)
{
	if (w->property("role").toString() == QLatin1String(role) && w->property("tone").toString() == tone &&
	    w->property("tint").toString() == tint)
		return;
	w->setProperty("role", role);
	w->setProperty("tone", tone);
	w->setProperty("tint", tint);
	ui::repolish(w);
}

// The row's words in full where the well has room for them beside what
// shares it (Start now; the clock and Stop), else a shorter form, and none
// at all where even that would be cut: the beacon still says it, and the
// row says the words on hover.
void StartPanel::fitTitle()
{
	const Stage stage = startview::view(following, phase, obsBusy, blocked).stage;
	QStringList forms;
	// Measured as the stylesheet draws them at their widest (running: bold
	// and spaced), so a change of tone never changes the form.
	QFont f = title->font();
	f.setWeight(QFont::Normal);
	const QMargins m = well->layout()->contentsMargins();
	const int gap = well->layout()->spacing();
	int room = well->width() - m.left() - m.right() - beacon->width() - gap;
	switch (stage) {
	case Stage::StartButton:
		return;
	case Stage::Waiting:
		forms = {tr("Waiting for OBS to stream or record"), tr("Waiting for OBS"), tr("Waiting")};
		room -= startNow->sizeHint().width() + gap;
		break;
	case Stage::Connecting:
		forms = {tr("Connecting…")};
		f.setWeight(QFont::DemiBold);
		room -= stopButton->sizeHint().width() + gap;
		break;
	case Stage::Live:
		forms = {tr("CAPTIONING"), tr("ON")};
		f.setWeight(QFont::Bold);
		f.setLetterSpacing(QFont::AbsoluteSpacing, letter_space(1));
		room -= stopButton->sizeHint().width() + gap;
		if (secs >= 0) {
			QFont cf = clockLabel->font();
			cf.setWeight(QFont::DemiBold); // as the stylesheet draws it
			room -= QFontMetrics(cf).horizontalAdvance(clockLabel->text()) + 2 + gap;
		}
		break;
	case Stage::Stopping:
		forms = {tr("Stopping…")};
		break;
	}
	// A pixel to spare: a label a hair too narrow clips its last letter.
	QString text;
	for (const QString &form : forms)
		if (QFontMetrics(f).horizontalAdvance(form) + 2 <= room) {
			text = form;
			break;
		}
	if (title->text() != text)
		title->setText(text);
	title->setVisible(!text.isEmpty());
	// Running, the short form's own long one is its sentence case.
	const QString whole = stage == Stage::Live ? tr("Captioning") : forms.first();
	well->setToolTip(text == forms.first() ? QString() : whole);
}

void StartPanel::refresh()
{
	const startview::View view = startview::view(following, phase, obsBusy, blocked);

	{
		const QSignalBlocker b(mode);
		mode->setChecked(following);
	}

	// What goes is hidden before what comes is shown: showing a widget
	// lays the dock out at once, with everything that still shows, and
	// Start now beside Stop and the clock for that moment made it wider.
	const bool button = view.stage == Stage::StartButton;
	const struct {
		QWidget *part;
		bool shown;
	} parts[] = {{startNow, view.stage == Stage::Waiting},
		     {stopButton, view.stage == Stage::Connecting || view.stage == Stage::Live},
		     {clockLabel, view.stage == Stage::Live && secs >= 0},
		     {startButton, button},
		     {well, !button}};
	for (const auto &p : parts)
		if (!p.shown)
			p.part->hide();
	for (const auto &p : parts)
		if (p.shown)
			p.part->show();
	startButton->setEnabled(view.startEnabled);
	// No line under the row (Alex, 2026-12-07): the switch's tooltip says
	// what it does; OBS already streaming or recording is said on Start's.
	startButton->setToolTip(blocked		    ? blockedWhy
				: view.obsAlreadyOn ? tr("OBS is already streaming or recording: start here. Next "
							 "time captions start by themselves.")
						    : QString());

	using Mark = Beacon::Mark;
	QString tone = QStringLiteral("brand");
	// The tone the words are drawn in, where a warning colours the row.
	QString wordsTone;
	// What the row says, whichever form fitTitle shows.
	QString said;
	switch (view.stage) {
	case Stage::StartButton:
		beacon->set(tone, Mark::Dot);
		break;
	case Stage::Waiting:
		beacon->set(tone, Mark::Pulse);
		startNow->setEnabled(view.startEnabled);
		startNow->setToolTip(blocked ? blockedWhy : tr("Start captions without waiting for OBS"));
		said = tr("Waiting for OBS to stream or record");
		break;
	case Stage::Connecting:
		tone = QStringLiteral("warn");
		beacon->set(tone, Mark::Spin);
		said = tr("Connecting…");
		break;
	case Stage::Live:
		tone = level == "error" ? QStringLiteral("error") : level == "warn" ? QStringLiteral("warn")
										    : QStringLiteral("live");
		// A warning's colour over it, never a lesser one than its own (an
		// error stays red under an amber warning). The words keep their
		// level's weight and spacing, so nothing in the row moves.
		wordsTone = tone;
		if (alert == "error")
			tone = QStringLiteral("error");
		else if (!alert.isEmpty() && tone != "error")
			tone = QStringLiteral("warn");
		beacon->set(tone, tone == "live" ? Mark::Pulse : Mark::Dot);
		said = tr("Captioning");
		clockLabel->setText(QString::fromStdString(startview::clock(secs)));
		break;
	case Stage::Stopping:
		tone = QStringLiteral("neutral");
		beacon->set(tone, Mark::Spin);
		said = tr("Stopping…");
		break;
	}
	well->setTone(tone, view.stage == Stage::Live && !alert.isEmpty());
	stopButton->setEnabled(view.stopEnabled);
	if (wordsTone.isEmpty())
		wordsTone = tone;
	setRoleTone(title, "pilltitle", wordsTone, tone == wordsTone ? QString() : tone);
	fitTitle();
	well->setAccessibleName(said + (clockLabel->isVisibleTo(well) ? QStringLiteral(" ") + clockLabel->text()
								      : QString()));
}
