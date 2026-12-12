#include "start-panel.hpp"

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
	void setTone(const QString &t)
	{
		if (t == tone)
			return;
		tone = t;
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
		p.setBrush(quiet ? rgba(t.fgRgb, t.dark ? 13 : 10) : rgba(toneRgb(t, tone), t.dark ? 34 : 24));
		const QRectF r = rect();
		p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
	}

private:
	QString tone = QStringLiteral("brand");
};

// "Start with OBS", as a small switch and its words, at text size: a
// setting of the row above it, not a control of the page's weight.
class StartPanel::ModeSwitch : public QAbstractButton {
public:
	explicit ModeSwitch(const QString &text, QWidget *parent) : QAbstractButton(parent)
	{
		setText(text);
		setCheckable(true);
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::TabFocus);
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	}
	QSize sizeHint() const override
	{
		return QSize(TRACK_W + GAP + fontMetrics().horizontalAdvance(text()) + 4, HEIGHT);
	}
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
		const QRectF track(0.5, (height() - TRACK_H) / 2.0, TRACK_W, TRACK_H);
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
		p.drawText(QRectF(TRACK_W + GAP, 0, width() - TRACK_W - GAP, height()), Qt::AlignVCenter | Qt::AlignLeft,
			   text());
	}

private:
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
	startButton = new QPushButton(tr("Start transcribing"));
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
	startNow->setToolTip(tr("Start transcribing without waiting for OBS"));
	// Starting by hand is choosing manual: Start with OBS is turned off, so
	// OBS stopping doesn't end what was started here (Alex, 2026-12-07).
	connect(startNow, &QToolButton::clicked, this, [this]() {
		if (following) {
			following = false;
			refresh();
			emit followChanged(false);
		}
		emit startClicked();
	});
	stopButton = new QPushButton(QStringLiteral("■  ") + tr("Stop"), well);
	stopButton->setProperty("role", "pillstop");
	stopButton->setCursor(Qt::PointingHandCursor);
	stopButton->setToolTip(tr("Stop transcribing"));
	connect(stopButton, &QPushButton::clicked, this, &StartPanel::stopClicked);
	wh->addWidget(beacon, 0, Qt::AlignVCenter);
	wh->addWidget(title, 0, Qt::AlignVCenter);
	wh->addWidget(clockLabel, 0, Qt::AlignVCenter);
	wh->addStretch(1);
	wh->addWidget(startNow, 0, Qt::AlignVCenter);
	wh->addWidget(stopButton, 0, Qt::AlignVCenter);
	well->installEventFilter(this);
	v->addWidget(well);

	// Above the row, at its top right and at text size: how it starts.
	mode = new ModeSwitch(tr("Start with OBS"), this);
	mode->setToolTip(tr("Start and stop transcribing when OBS starts and stops streaming or recording"));
	mode->setChecked(true);
	connect(mode, &QAbstractButton::clicked, this, [this](bool on) {
		if (on == following)
			return;
		following = on;
		refresh();
		emit followChanged(on);
	});
	auto *mh = new QHBoxLayout;
	mh->setContentsMargins(0, 0, 0, 0);
	mh->addStretch(1);
	mh->addWidget(mode);
	v->insertLayout(0, mh);
	v->insertSpacing(1, 16); // clear of the row, so a click meant for one never lands on the other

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

static void setRoleTone(QWidget *w, const char *role, const QString &tone)
{
	if (w->property("role").toString() == QLatin1String(role) && w->property("tone").toString() == tone)
		return;
	w->setProperty("role", role);
	w->setProperty("tone", tone);
	ui::repolish(w);
}

void StartPanel::fitTitle()
{
	if (startview::view(following, phase, obsBusy, blocked).stage != Stage::Waiting)
		return;
	const QString full = tr("Waiting for OBS to go live"), brief = tr("Waiting for OBS");
	const QMargins m = well->layout()->contentsMargins();
	const int room = well->width() - m.left() - m.right() - beacon->width() - startNow->sizeHint().width() - 2 * 8;
	QFont f = title->font();
	const QString text = QFontMetrics(f).horizontalAdvance(full) <= room ? full : brief;
	if (title->text() != text)
		title->setText(text);
}

void StartPanel::refresh()
{
	const startview::View view = startview::view(following, phase, obsBusy, blocked);

	{
		const QSignalBlocker b(mode);
		mode->setChecked(following);
	}

	const bool button = view.stage == Stage::StartButton;
	startButton->setVisible(button);
	startButton->setEnabled(view.startEnabled);
	// No line under the row (Alex, 2026-12-07): the switch's tooltip says
	// what With OBS does; OBS already live is said on Start's.
	startButton->setToolTip(blocked		    ? blockedWhy
				: view.obsAlreadyOn ? tr("OBS is already live or recording: start here. Next time "
							 "it starts by itself.")
						    : QString());
	well->setVisible(!button);

	using Mark = Beacon::Mark;
	QString tone = QStringLiteral("brand");
	startNow->setVisible(view.stage == Stage::Waiting);
	stopButton->setVisible(view.stage == Stage::Connecting || view.stage == Stage::Live);
	clockLabel->setVisible(view.stage == Stage::Live && secs >= 0);
	switch (view.stage) {
	case Stage::StartButton:
		beacon->set(tone, Mark::Dot);
		break;
	case Stage::Waiting:
		beacon->set(tone, Mark::Pulse);
		startNow->setEnabled(view.startEnabled);
		startNow->setToolTip(blocked ? blockedWhy : tr("Start transcribing without waiting for OBS"));
		title->setText(tr("Waiting for OBS to go live"));
		fitTitle();
		break;
	case Stage::Connecting:
		tone = QStringLiteral("warn");
		beacon->set(tone, Mark::Spin);
		title->setText(tr("Connecting…"));
		break;
	case Stage::Live:
		tone = level == "error" ? QStringLiteral("error") : level == "warn" ? QStringLiteral("warn")
										    : QStringLiteral("live");
		beacon->set(tone, tone == "live" ? Mark::Pulse : Mark::Dot);
		title->setText(tr("LIVE"));
		clockLabel->setText(QString::fromStdString(startview::clock(secs)));
		break;
	case Stage::Stopping:
		tone = QStringLiteral("neutral");
		beacon->set(tone, Mark::Spin);
		title->setText(tr("Stopping…"));
		break;
	}
	well->setTone(tone);
	stopButton->setEnabled(view.stopEnabled);
	setRoleTone(title, "pilltitle", tone);
	well->setAccessibleName(title->text() + (clockLabel->isVisibleTo(well) ? QStringLiteral(" ") + clockLabel->text()
									       : QString()));
}
