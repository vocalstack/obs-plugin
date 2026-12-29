// The dock test: the plugin's dock drawn off screen, with no OBS window and a
// made-up VocalStack on this computer (tests/e2e/fake_vocalstack.py), and
// measured against what tests/dock/scenarios.json expects of each scenario:
// how narrow the dock can be, that the Start/Stop row is one height in every
// state and nothing in it is cut, and what the dock says.
//
//   dock-test <scenarios.json> <scenario name> <out folder> [OBS locale [rtl]]
//
// With an OBS locale (ru-RU), the dock is drawn in that language, as in an
// OBS set to it: the same measurements, and what the scenario says in English
// must show in the language instead. `rtl`: laid out right to left as well.
//
// From the environment (tests/dock/run.py sets them): DOCK_TEST_CONFIG, the
// folder holding this scenario's settings.json; DOCK_TEST_FONTS, the folder of
// OBS's own typeface; DOCK_TEST_LOCALE, the plugin's en-US.ini; and
// VOCALSTACK_API, the stand-in's address.
#include <obs-module.h>
#include <obs.h>
#include <util/bmem.h>

#include <QAbstractButton>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QPointer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QLabel>
#include <QLocale>
#include <QMap>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QStyleFactory>
#include <QSysInfo>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "dock.hpp"
#include "session.hpp"
#include "spoken-choice.hpp"
#include "spoken-language.hpp"
#include "start-panel.hpp"
#include "stream-link.hpp"
#include "translator.hpp"
#include "ui.hpp"

// ---------------------------------------------------------------- what OBS gives a module

static QByteArray configDir;
static QHash<QByteArray, QByteArray> texts;

extern "C" obs_module_t *obs_current_module(void)
{
	return nullptr;
}

extern "C" const char *obs_module_text(const char *key)
{
	auto it = texts.find(key);
	return it == texts.end() ? key : it->constData();
}

extern "C" char *obs_module_get_config_path(obs_module_t *, const char *file)
{
	return bstrdup((configDir + "/" + file).constData());
}

// The plugin's words, as OBS reads them from its locale file: Key="words".
static void loadLocale(const QString &path)
{
	QFile ini(path);
	if (!ini.open(QIODevice::ReadOnly))
		return;
	for (const QByteArray &raw : ini.readAll().split('\n')) {
		const QByteArray line = raw.trimmed();
		const int eq = int(line.indexOf('='));
		if (eq <= 0 || line.size() < eq + 3 || line[eq + 1] != '"' || !line.endsWith('"'))
			continue;
		QByteArray value = line.mid(eq + 2, line.size() - eq - 3);
		value.replace("\\n", "\n").replace("\\\"", "\"");
		texts.insert(line.left(eq), value);
	}
}

// ---------------------------------------------------------------- saying what was found

static int failures = 0, passes = 0;

static void check(bool good, const QString &what, const QString &detail = QString())
{
	std::printf("%s %s%s\n", good ? "ok  " : "FAIL", what.toUtf8().constData(),
		    detail.isEmpty() ? "" : ("  [" + detail + "]").toUtf8().constData());
	std::fflush(stdout);
	good ? passes++ : failures++;
}

static void note(const QString &text)
{
	std::printf("     %s\n", text.toUtf8().constData());
	std::fflush(stdout);
}

static void settle(int rounds = 8)
{
	for (int i = 0; i < rounds; i++) {
		QCoreApplication::sendPostedEvents();
		QCoreApplication::processEvents();
	}
}

static QString plain(QString text)
{
	static const QRegularExpression tag("<[^>]*>");
	text.remove(tag).replace("&nbsp;", " ").replace("&amp;", "&").replace(QChar(0xA0), ' ');
	return text.simplified();
}

// Everything the dock says now: each visible label's and button's words, each
// list's choice, and each visible widget's accessible name.
static QSet<QString> saidBy(QWidget *root)
{
	QSet<QString> said;
	auto add = [&said](const QString &text) {
		const QString words = plain(text);
		if (!words.isEmpty())
			said << words;
	};
	for (QWidget *w : root->findChildren<QWidget *>()) {
		if (!w->isVisible())
			continue;
		add(w->accessibleName());
		if (auto *elided = qobject_cast<ui::ElidedLabel *>(w))
			add(elided->fullText());
		else if (auto *label = qobject_cast<QLabel *>(w))
			add(label->text());
		else if (auto *button = qobject_cast<QAbstractButton *>(w))
			add(button->text());
		else if (auto *box = qobject_cast<QComboBox *>(w))
			add(box->currentText());
	}
	return said;
}

static bool inPage(const QWidget *w)
{
	for (const QWidget *p = w->parentWidget(); p; p = p->parentWidget())
		if (qobject_cast<const QScrollArea *>(p))
			return true;
	return false;
}

// What is cut in the scrolling page (the cards) at the dock's width now: a
// label or button with less room than its words need, one shortened with "…",
// one past the page's edge, or a page wider than the dock shows.
static QStringList cutInCards(QWidget *dock, QStringList *wide = nullptr)
{
	QStringList cut;
	for (QScrollArea *area : dock->findChildren<QScrollArea *>())
		if (area->widget() && area->isVisible() && area->widget()->width() > area->viewport()->width()) {
			// What asks for the width: from the page down, the part that
			// asks for the most at each step, to one that holds no other.
			QStringList parts;
			for (QWidget *w = area->widget(); w;) {
				QWidget *widest = nullptr;
				int most = 0;
				for (QWidget *child : w->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
					const int asks = qMax(child->minimumSizeHint().width(), child->minimumWidth());
					if (child->isVisible() && asks > most) {
						most = asks;
						widest = child;
					}
				}
				if (widest) {
					QString words = widest->accessibleName();
					if (auto *label = qobject_cast<QLabel *>(widest))
						words = label->text();
					else if (auto *button = qobject_cast<QAbstractButton *>(widest))
						words = button->text();
					if (!plain(words).isEmpty() || widest->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly).isEmpty())
						parts << QStringLiteral("%1 \"%2\" asks %3").arg(widest->metaObject()->className(), plain(words).left(40)).arg(most);
				}
				w = widest;
			}
			parts = parts.mid(qMax(0, int(parts.size()) - 3));
			const QString said = QStringLiteral("the page is %1 wide in a view of %2%3")
						     .arg(area->widget()->width())
						     .arg(area->viewport()->width())
						     .arg(parts.isEmpty() ? QString() : "; widest: " + parts.mid(0, 5).join(", "));
			cut << said;
			if (wide)
				*wide << said;
		}
	auto past = [](QWidget *w) {
		for (QWidget *p = w->parentWidget(); p; p = p->parentWidget())
			if (auto *area = qobject_cast<QScrollArea *>(p))
				return w->mapTo(area->viewport(), QPoint(0, 0)).x() + w->width() - area->viewport()->width();
		return 0;
	};
	for (QWidget *w : dock->findChildren<QWidget *>()) {
		if (!w->isVisible() || !inPage(w))
			continue;
		QString words;
		bool tight = false;
		if (auto *elided = qobject_cast<ui::ElidedLabel *>(w)) {
			words = elided->fullText();
			tight = elided->text() != elided->fullText();
		} else if (auto *label = qobject_cast<QLabel *>(w)) {
			words = label->text();
			tight = label->wordWrap() ? label->height() < label->heightForWidth(label->width())
						  : label->width() < label->minimumSizeHint().width();
		} else if (auto *button = qobject_cast<QAbstractButton *>(w)) {
			words = button->text();
			tight = button->width() < button->minimumSizeHint().width();
		} else {
			continue;
		}
		if (plain(words).isEmpty())
			continue;
		if (tight || past(w) > 0)
			cut << QStringLiteral("\"%1\" (%2 wide%3)")
				       .arg(plain(words).left(40))
				       .arg(w->width())
				       .arg(past(w) > 0 ? QStringLiteral(", %1 past the edge").arg(past(w)) : QString());
	}
	return cut;
}

// What makes the dock ask for the width it does: the widest of its visible
// parts that hold no other widget, with what they say (for a failure's line).
static QString widestParts(QWidget *dock, int over)
{
	QStringList parts;
	for (QWidget *w : dock->findChildren<QWidget *>()) {
		if (!w->isVisible() || inPage(w) || !w->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly).isEmpty())
			continue;
		const int asks = qMax(w->minimumSizeHint().width(), w->minimumWidth());
		const int left = w->mapTo(dock, QPoint(0, 0)).x();
		if (left + asks + left <= over)
			continue; // with as much room again on its right as it has on its left, it fits
		QString words = w->accessibleName();
		if (auto *label = qobject_cast<QLabel *>(w))
			words = label->text();
		else if (auto *button = qobject_cast<QAbstractButton *>(w))
			words = button->text();
		parts << QStringLiteral("%1 \"%2\" asks %3 at x %4").arg(w->metaObject()->className(), plain(words).left(40)).arg(asks).arg(left);
	}
	return parts.isEmpty() ? QString() : "; widest: " + parts.mid(0, 5).join(", ");
}

// ---------------------------------------------------------------- the Start/Stop row

struct RowState {
	const char *name;
	bool follow;
	startview::Phase phase;
	long long secs;
};

// The states the row is checked in. The first is the one "idle" means when
// captions are started by hand; "waiting" is idle while following OBS.
static const RowState ROW_STATES[] = {
	{"idle", false, startview::Phase::Idle, -1},
	{"waiting for OBS", true, startview::Phase::Idle, -1},
	{"connecting", false, startview::Phase::Starting, -1},
	{"running, 0:07", false, startview::Phase::Live, 7},
	{"running, 1:02:03", false, startview::Phase::Live, 3723},
	{"stopping", false, startview::Phase::Stopping, -1},
};

// The row as it shows now: the Start button, or the well that takes its
// place while waiting, connecting, running and stopping.
static QWidget *startRow(StartPanel *panel, const QString &startWords)
{
	for (QPushButton *b : panel->findChildren<QPushButton *>())
		if (b->isVisible() && b->text() == startWords)
			return b;
	for (QLabel *l : panel->findChildren<QLabel *>())
		if (l->property("role").toString() == QLatin1String("pilltitle") && l->parentWidget()->isVisible())
			return l->parentWidget();
	return nullptr;
}

// What in the row has less room than it needs, or lies outside it.
static QStringList cutInRow(QWidget *row, QWidget *dock)
{
	QStringList cut;
	const int left = row->mapTo(dock, QPoint(0, 0)).x();
	if (left < 0 || left + row->width() > dock->width())
		cut << QStringLiteral("the row spans %1..%2 in a dock %3 wide").arg(left).arg(left + row->width()).arg(dock->width());
	if (auto *button = qobject_cast<QAbstractButton *>(row))
		if (button->width() < button->minimumSizeHint().width())
			cut << QStringLiteral("\"%1\" has %2 of %3").arg(button->text()).arg(button->width()).arg(button->minimumSizeHint().width());
	for (QWidget *w : row->findChildren<QWidget *>()) {
		if (!w->isVisible())
			continue;
		const int x = w->mapTo(row, QPoint(0, 0)).x();
		QString words;
		int needs = 0;
		if (auto *label = qobject_cast<QLabel *>(w)) {
			words = label->text();
			// The row's words are set in a form that fits: the form shown must.
			needs = label->fontMetrics().horizontalAdvance(plain(words));
		} else if (auto *button = qobject_cast<QAbstractButton *>(w)) {
			words = button->text();
			needs = button->minimumSizeHint().width();
		} else {
			continue;
		}
		if (words.isEmpty())
			continue;
		if (w->width() < needs)
			cut << QStringLiteral("\"%1\" has %2 of %3").arg(plain(words)).arg(w->width()).arg(needs);
		if (x < 0 || x + w->width() > row->width())
			cut << QStringLiteral("\"%1\" spans %2..%3 in a row %4 wide").arg(plain(words)).arg(x).arg(x + w->width()).arg(row->width());
	}
	return cut;
}

// ---------------------------------------------------------------- one scenario

static QWidget *host = nullptr;
static Dock *dock = nullptr;
static QString outDir, scenarioName;
// The OBS locale the dock is drawn in; empty: English.
static QString language;

// A scenario's English words in the dock's language (themselves, where the
// language has no translation or the words are not the interface's own).
static QString inLanguage(const QString &english)
{
	const QString words = QCoreApplication::translate("Dock", english.toUtf8().constData());
	// "■ Stop" is the sign and the word: the word is what is translated.
	if (words == english && english.startsWith(QStringLiteral("■ ")))
		return english.left(2) + inLanguage(english.mid(2));
	// As what the dock says is compared: a translation may hold a space
	// that does not break.
	return words == english ? words : plain(words);
}

static void picture(const QString &name)
{
	settle(2);
	host->grab().save(outDir + "/" + scenarioName + "-" + name + ".png");
}

static void resizeTo(int width, int height)
{
	host->resize(width, height);
	settle();
}

// A thing to click before looking: by its words or its accessible name.
static bool click(const QString &asked)
{
	const QString words = plain(asked); // "+  New request" has two spaces
	for (QAbstractButton *b : dock->findChildren<QAbstractButton *>())
		if (b->isVisible() && (plain(b->text()) == words || plain(b->accessibleName()) == words || plain(b->toolTip()) == words)) {
			b->click();
			// Until what it opened has finished turning or sliding: the
			// pictures show it at rest.
			QElapsedTimer opening;
			opening.start();
			while (opening.elapsed() < 400)
				settle(1);
			settle();
			return true;
		}
	return false;
}

// Where everything on the dock is: each visible widget's place in it. Not
// the marks at the end of a row's options, which come and go in a place of
// their own, nor what lies over the page (a window by itself).
static QHash<QWidget *, QRect> places()
{
	QHash<QWidget *, QRect> all;
	for (QWidget *w : dock->findChildren<QWidget *>())
		if (w->isVisible() && w->window() == dock->window() && !qobject_cast<ui::NoteMark *>(w))
			all.insert(w, QRect(w->mapTo(dock, QPoint(0, 0)), w->size()));
	return all;
}

// What moved, came or went between two looks.
static QStringList moved(const QHash<QWidget *, QRect> &was, const QHash<QWidget *, QRect> &now)
{
	auto named = [](QWidget *w) {
		QString words = w->accessibleName();
		if (auto *label = qobject_cast<QLabel *>(w))
			words = label->text();
		return QStringLiteral("%1 \"%2\"").arg(w->metaObject()->className(), plain(words).left(40));
	};
	QStringList found;
	for (auto it = was.begin(); it != was.end(); ++it)
		if (!now.contains(it.key()))
			found << named(it.key()) + " went";
		else if (now.value(it.key()) != it.value())
			found << QStringLiteral("%1 from %2,%3 %4x%5 to %6,%7 %8x%9")
					 .arg(named(it.key()))
					 .arg(it->x()).arg(it->y()).arg(it->width()).arg(it->height())
					 .arg(now[it.key()].x()).arg(now[it.key()].y()).arg(now[it.key()].width()).arg(now[it.key()].height());
	for (auto it = now.begin(); it != now.end(); ++it)
		if (!was.contains(it.key()))
			found << named(it.key()) + " came";
	return found;
}

// OUTPUT's switches, flicked there and back: the page stays where it is, and
// a row's mark says all it has to say.
static void flick(const QJsonArray &names, const QList<int> &widths, int tall)
{
	for (const QJsonValue v : names) {
		const QString name = inLanguage(v.toString());
		ui::Switch *onOff = nullptr;
		for (ui::Switch *s : dock->findChildren<ui::Switch *>())
			if (s->isVisible() && plain(s->accessibleName()) == plain(name))
				onOff = s;
		if (!onOff) {
			check(false, QStringLiteral("the switch \"%1\" is there").arg(name));
			continue;
		}
		for (int w : widths) {
			resizeTo(w, tall);
			for (int turn = 0; turn < 2; turn++) {
				const bool was = onOff->isChecked();
				const auto before = places();
				onOff->click();
				settle();
				// A bubble that opened by itself: seen to be whole below.
				if (QWidget *over = QApplication::activePopupWidget()) {
					const QRect box = over->geometry();
					// Across the screen only: the test's dock is taller than
					// its screen, and the bubble stays by its mark.
					const QRect room = over->screen()->availableGeometry();
					bool whole = box.left() >= room.left() && box.right() <= room.right();
					for (QLabel *l : over->findChildren<QLabel *>())
						whole = whole && l->height() >= l->heightForWidth(l->width()) && l->width() <= box.width();
					check(whole, QStringLiteral("at %1 px: what \"%2\" says when it is turned on is whole").arg(w).arg(name));
					over->grab().save(outDir + "/" + scenarioName + "-" + QString::number(w) + "-bubble.png");
					over->close();
					settle();
				}
				const QStringList what = moved(before, places());
				check(onOff->isChecked() != was && what.isEmpty(),
				      QStringLiteral("at %1 px: turning \"%2\" %3 moves nothing").arg(w).arg(name, was ? "off" : "on"),
				      onOff->isChecked() == was ? QStringLiteral("it did not turn") : what.mid(0, 4).join("; "));
				picture(QStringLiteral("%1-%2-%3").arg(w).arg(QString(v.toString()).toLower().replace(' ', '-'), was ? "off" : "on"));
			}
		}
	}
}

// The field for the spoken language that shows now (INPUT's, or the broadcast
// editor's).
static ui::SpokenChoice *spokenField()
{
	for (ui::SpokenChoice *f : dock->findChildren<ui::SpokenChoice *>())
		if (f->isVisible())
			return f;
	return nullptr;
}

// The addresses under the Viewer link row, in every state they can be in: each
// is whole or shortened to its own code, in its line and beside its button, and
// going from one state to another moves nothing.
static void addresses(const QList<int> &widths, int tall)
{
	using Lines = ui::LinkLines;
	using Line = Lines::Line;
	using State = Lines::State;
	Lines *lines = nullptr;
	for (Lines *l : dock->findChildren<Lines *>())
		if (l->isVisible())
			lines = l;
	auto *audience = dock->findChild<ui::LinkAudience *>();
	check(lines && audience, "the viewer link's addresses are there");
	if (!lines || !audience)
		return;
	const State was[3] = {lines->state(Line::Broadcast), lines->state(Line::Transcript), lines->state(Line::Video)};
	auto of = [](State::Is is, const QString &url = QString(), bool canMake = false) {
		State s;
		s.is = is;
		s.url = url;
		s.canMake = canMake;
		return s;
	};
	const State live = of(State::There, "https://live.vocalstack.com/sunday-stream"), read = of(State::There, "https://share.vocalstack.com/makpd4kvjje4"),
		    watch = of(State::There, "https://video.vocalstack.com/makpd4kvjje4"), none = of(State::None), notYet = of(State::NotYet);
	State hidden = live, failed = of(State::Failed);
	hidden.locked = true;
	failed.why = "Couldn't make the viewer link: no link came back";
	const struct {
		const char *name;
		State broadcast, transcript, video;
		int viewers;
		ui::LinkAudience::Qr qr;
	} STATES[] = {
		{"off", none, none, none, -1, ui::LinkAudience::Qr::None},
		{"before", none, notYet, notYet, -1, ui::LinkAudience::Qr::None},
		{"making", none, of(State::Making), of(State::Making), -1, ui::LinkAudience::Qr::None},
		{"made", none, read, watch, -1, ui::LinkAudience::Qr::None},
		{"failed", none, failed, notYet, -1, ui::LinkAudience::Qr::None},
		{"broadcast", live, of(State::NotYet, QString(), true), of(State::NotYet, QString(), true), 1, ui::LinkAudience::Qr::Add},
		{"broadcast and links", hidden, read, watch, 250, ui::LinkAudience::Qr::InScene},
	};
	// The row as with its switch on, whichever way that is here.
	QWidget *off = nullptr;
	for (QWidget *w = lines; w && !w->isEnabled(); w = w->parentWidget())
		off = w;
	if (off)
		off->setEnabled(true);
	// How narrow the dock goes depends on the system's font.
	int narrowest = INT_MAX;
	for (int w : widths)
		narrowest = qMin(narrowest, w);
	ui::setStill(true);
	for (int w : widths) {
		resizeTo(w, tall);
		QHash<QWidget *, QRect> before;
		for (const auto &s : STATES) {
			lines->setState(Line::Broadcast, s.broadcast);
			lines->setState(Line::Transcript, s.transcript);
			lines->setState(Line::Video, s.video);
			audience->setViewers(s.viewers);
			audience->setQr(s.qr);
			settle();
			// Within a line its address is as wide as it is, and its
			// button there or not; nothing else changes its place.
			QHash<QWidget *, QRect> now = places();
			for (auto *part : lines->findChildren<QAbstractButton *>())
				now.remove(part);
			now.remove(audience);
			if (!before.isEmpty())
				check(moved(before, now).isEmpty(), QStringLiteral("at %1 px: the viewer link's addresses, %2: nothing moves").arg(w).arg(s.name),
				      moved(before, now).mid(0, 4).join("; "));
			before = now;
			QStringList wrong;
			for (auto *words : lines->findChildren<ui::LinkWords *>()) {
				if (!words->isVisible())
					continue;
				const QString said = words->accessibleName();
				const char *code = said.contains("sunday-stream") ? "sunday-stream" : said.contains("vocalstack.com") ? "makpd4kvjje4" : "";
				// In the narrowest dock the broadcast's address, beside its QR
				// code, may be cut to its end: whole on hover and when copied.
				const QString tail = QString(words->text()).remove(QStringLiteral("…"));
				if (w == narrowest && said.contains("sunday-stream") && tail.size() >= 6 && QString(code).endsWith(tail))
					; // its end is there
				else if (!words->text().endsWith(code) || (!*code && words->text().contains(QStringLiteral("…"))))
					wrong << "cut: " + words->text();
				for (auto *button : lines->findChildren<ui::GlyphButton *>(QString(), Qt::FindDirectChildrenOnly))
					if (button->isVisible() && button->geometry().intersects(words->geometry().adjusted(3, 0, -3, 0)))
						wrong << "over a button: " + words->text();
				if (audience->geometry().intersects(words->geometry().adjusted(3, 0, -3, 0)))
					wrong << "over the QR code: " + words->text();
				if (!lines->rect().adjusted(-1, 0, 1, 0).contains(words->geometry().adjusted(3, 0, -3, 0)))
					wrong << "past the edge: " + words->text();
			}
			if (!lines->rect().contains(audience->geometry()))
				wrong << "the QR code past the edge";
			const int end = lines->layoutDirection() == Qt::RightToLeft ? 0 : lines->width() - 28;
			for (auto *button : lines->findChildren<ui::GlyphButton *>(QString(), Qt::FindDirectChildrenOnly))
				if (button->isVisible() && button->x() != end)
					wrong << "a button out of its column";
			check(wrong.isEmpty(), QStringLiteral("at %1 px: the viewer link's addresses, %2: whole in their lines").arg(w).arg(s.name), wrong.join("; "));
			picture(QStringLiteral("%1-links-%2").arg(w).arg(QString(s.name).replace(' ', '-')));
		}
	}
	ui::setStill(false);
	// The clipboard copies the whole address and says so with a tick; the plus
	// asks for the link.
	lines->copy(Line::Video);
	check(QGuiApplication::clipboard()->text() == watch.url, "a clipboard copies the line's whole address", QGuiApplication::clipboard()->text());
	int ticks = 0;
	for (auto *button : lines->findChildren<ui::GlyphButton *>(QString(), Qt::FindDirectChildrenOnly))
		ticks += button->glyph() == ui::GlyphButton::Glyph::Tick;
	check(ticks == 1, "and ticks, on its line alone", QString::number(ticks));
	// (Not the dock's own answer to it: there is no stream to make one for.)
	lines->setState(Line::Transcript, of(State::NotYet, QString(), true));
	int asked = 0;
	const auto counts = QObject::connect(lines, &Lines::make, lines, [&asked](Line line) { asked += line == Line::Transcript; });
	for (auto *button : lines->findChildren<ui::GlyphButton *>(QString(), Qt::FindDirectChildrenOnly))
		if (button->glyph() == ui::GlyphButton::Glyph::Plus)
			button->click();
	QObject::disconnect(counts);
	check(asked == 1, "a plus asks for the link");
	// With no address to be had yet, a click on the line or its button says why.
	// (The dock answered the plus by setting the row as its switch is.)
	if (off)
		off->setEnabled(true);
	State waits = of(State::NotYet);
	waits.why = "This link is made when you start captions.";
	auto bubble = [lines]() -> QWidget * {
		for (QWidget *w : lines->findChildren<QWidget *>())
			if (w->windowType() == Qt::Popup && w->isVisible())
				return w;
		return nullptr;
	};
	lines->setState(Line::Transcript, waits);
	settle();
	for (const bool onButton : {true, false}) {
		if (onButton) {
			for (auto *button : lines->findChildren<ui::GlyphButton *>(QString(), Qt::FindDirectChildrenOnly))
				if (button->accessibleDescription() == waits.why)
					button->click();
		} else {
			const QPointF at(40, 28 + 14);
			QMouseEvent down(QEvent::MouseButtonPress, at, lines->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
			QMouseEvent up(QEvent::MouseButtonRelease, at, lines->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
			QCoreApplication::sendEvent(lines, &down);
			QCoreApplication::sendEvent(lines, &up);
		}
		settle();
		QWidget *says = bubble();
		auto *words = says ? says->findChild<QLabel *>() : nullptr;
		check(words && words->text() == waits.why, onButton ? "an empty line's button says when there is a link" : "and so does the line");
		if (says && onButton)
			says->grab().save(outDir + "/" + scenarioName + "-link-why.png");
		lines->setState(Line::Transcript, read);
		settle();
		check(!bubble(), "and is gone once there is one");
		lines->setState(Line::Transcript, waits);
	}
	// The QR code's button puts it in the scene, and takes it out again.
	int added = 0, removed = 0;
	const auto adds = QObject::connect(audience, &ui::LinkAudience::addQr, audience, [&added]() { added++; });
	const auto removes = QObject::connect(audience, &ui::LinkAudience::removeQr, audience, [&removed]() { removed++; });
	auto *qrButton = audience->findChild<ui::GlyphButton *>();
	audience->setQr(ui::LinkAudience::Qr::InScene);
	qrButton->click();
	check(added == 0 && removed == 1, "the QR code in the scene is taken out by its button");
	audience->setQr(ui::LinkAudience::Qr::Add);
	qrButton->click();
	check(added == 1 && removed == 1, "and put there by it");
	QObject::disconnect(adds);
	QObject::disconnect(removes);
	lines->setState(Line::Broadcast, was[0]);
	lines->setState(Line::Transcript, was[1]);
	lines->setState(Line::Video, was[2]);
	audience->setViewers(-1);
	audience->setQr(ui::LinkAudience::Qr::None);
	if (off)
		off->setEnabled(false);
	settle();
	// What is sent, greyed as while captions run: a click says why, and
	// changes nothing.
	ui::Segmented *send = nullptr;
	for (auto *s : dock->findChildren<ui::Segmented *>())
		if (auto *b = qobject_cast<QPushButton *>(s->option(true)); b && b->isVisible() && plain(b->text()) == plain(inLanguage("Audio + video")))
			send = s;
	check(send, "what is sent can be chosen");
	if (send && send->isEnabled()) {
		const QVariant sends = send->value();
		send->setEnabled(false);
		settle();
		QWidget *both = send->option(true);
		const QPointF at = QRectF(both->rect()).center();
		QMouseEvent down(QEvent::MouseButtonPress, at, both->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		QMouseEvent up(QEvent::MouseButtonRelease, at, both->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
		QCoreApplication::sendEvent(both, &down);
		QCoreApplication::sendEvent(both, &up);
		settle();
		QWidget *says = QApplication::activePopupWidget();
		auto *words = says ? says->findChild<QLabel *>() : nullptr;
		check(words && plain(words->text()) == plain(inLanguage("To change this, stop captions first, then start them again.")) && words->isEnabled(),
		      "while captions run, a click on what is sent says how to change it");
		check(send->value() == sends, "and changes nothing");
		if (says) {
			const QImage seen = says->grab().toImage();
			const bool darkPage = dock->palette().color(QPalette::Active, QPalette::Window).lightness() < 128;
			check((seen.pixelColor(seen.width() / 2, 5).lightness() < 128) == darkPage, "in the page's own colours");
			seen.save(outDir + "/" + scenarioName + "-send-why.png");
			says->close();
		}
		send->setEnabled(true);
		settle();
	}
	// The row off: a click on a line, or its button, turns it on.
	ui::Switch *onOff = nullptr;
	for (ui::Switch *s : dock->findChildren<ui::Switch *>())
		if (plain(s->accessibleName()) == plain(inLanguage("Viewer link")))
			onOff = s;
	check(onOff, "the viewer link has its switch");
	// The broadcast's line with none chosen, its button and its QR code: the
	// keys go to the list to choose one from, in view.
	if (lines->state(Line::Broadcast).is == State::Off) {
		QComboBox *list = nullptr;
		for (auto *box : dock->findChildren<QComboBox *>())
			if (box->isVisible() && plain(box->currentText()) == plain(inLanguage("No broadcast (save only)")))
				list = box;
		check(list, "the broadcasts' list is there");
		QScrollArea *page = nullptr;
		for (QWidget *w = lines; w && !page; w = w->parentWidget())
			page = qobject_cast<QScrollArea *>(w);
		resizeTo(widths.first(), 500); // too low for both at once
		for (int i = 0; list && page && i < 3; i++) {
			page->verticalScrollBar()->setValue(page->verticalScrollBar()->maximum());
			lines->setFocus();
			settle();
			if (i == 0) {
				const QPointF at(40, 14);
				QMouseEvent down(QEvent::MouseButtonPress, at, lines->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
				QMouseEvent up(QEvent::MouseButtonRelease, at, lines->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
				QCoreApplication::sendEvent(lines, &down);
				QCoreApplication::sendEvent(lines, &up);
			} else if (i == 1) {
				for (auto *button : lines->findChildren<ui::GlyphButton *>(QString(), Qt::FindDirectChildrenOnly))
					if (button->y() == 0)
						button->click();
			} else {
				qrButton->click();
			}
			settle();
			const QRect box(list->mapTo(page->viewport(), QPoint(0, 0)), list->size());
			check(dock->window()->focusWidget() == list && page->viewport()->rect().contains(box),
			      QStringLiteral("no broadcast: %1 leads to the list of them").arg(i == 0 ? "its line" : i == 1 ? "its button" : "its QR code"));
			if (i == 0)
				picture("to-broadcasts");
		}
		resizeTo(widths.last(), tall);
	}
	if (!onOff || onOff->isChecked())
		return;
	for (const int i : {1, 2}) {
		const auto still = places();
		if (i == 1) {
			const QPointF at(40, 28 * i + 14);
			QMouseEvent down(QEvent::MouseButtonPress, at, lines->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
			QMouseEvent up(QEvent::MouseButtonRelease, at, lines->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
			QCoreApplication::sendEvent(lines, &down);
			QCoreApplication::sendEvent(lines, &up);
		} else {
			for (auto *button : lines->findChildren<ui::GlyphButton *>(QString(), Qt::FindDirectChildrenOnly))
				if (button->y() == 28 * i)
					button->click();
		}
		settle();
		check(onOff->isChecked(), i == 1 ? "a click on the transcript's line turns the viewer link on" : "and one on the video's button");
		check(moved(still, places()).isEmpty(), "and moves nothing", moved(still, places()).mid(0, 4).join("; "));
		if (i == 1) {
			check(bubble(), "and says when the address comes");
		} else {
			// Only the sound is sent here: to the choice that sends both.
			auto *lead = qobject_cast<QPushButton *>(dock->window()->focusWidget());
			check(lead && plain(lead->text()) == plain(inLanguage("Audio + video")) && !lead->isChecked(),
			      "and with audio only leads to Audio + video, which stays to be chosen");
			for (auto *button : lines->findChildren<ui::GlyphButton *>(QString(), Qt::FindDirectChildrenOnly))
				if (button->y() == 28 * i) {
					lines->setFocus();
					button->click();
				}
			check(lead && dock->window()->focusWidget() == lead, "with the row on already too");
		}
		if (QWidget *says = bubble())
			says->close();
		onOff->click();
		settle();
	}
}

// Captions have stopped: Last transcript is there with the finished stream's
// two addresses to be made, and a plus makes both and copies the one pressed.
static void lastTranscript(const QString &id, const QList<int> &widths, int tall)
{
	using Lines = ui::LinkLines;
	using Line = Lines::Line;
	auto *session = dock->findChild<Session *>();
	check(session, "the dock has its session");
	if (!session)
		return;
	emit session->ended(id);
	settle();
	Lines *lines = nullptr;
	for (Lines *l : dock->findChildren<Lines *>())
		if (l->isVisible() && l->state(Line::Transcript).canMake)
			lines = l;
	check(lines, "Last transcript has its addresses, to be made");
	if (!lines)
		return;
	for (int w : widths) {
		resizeTo(w, tall);
		QStringList wide;
		cutInCards(dock, &wide);
		const QStringList cut = cutInCards(lines->parentWidget()->parentWidget()); // this card's own
		check(wide.isEmpty(), QStringLiteral("at %1 px: Last transcript is no wider than the dock").arg(w), wide.join("; "));
		check(cut.isEmpty(), QStringLiteral("at %1 px: Last transcript's words are whole").arg(w), cut.join("; "));
		lines->parentWidget()->parentWidget()->grab().save(outDir + "/" + scenarioName + QStringLiteral("-%1-last.png").arg(w));
	}
	const auto before = places();
	QGuiApplication::clipboard()->clear();
	// The second of the two: the video's.
	QList<ui::GlyphButton *> plus;
	for (auto *button : lines->findChildren<ui::GlyphButton *>())
		if (button->glyph() == ui::GlyphButton::Glyph::Plus)
			plus << button;
	check(plus.size() == 2, "each of its lines has a plus", QString::number(plus.size()));
	if (plus.size() != 2)
		return;
	plus.at(1)->click();
	check(lines->state(Line::Video).is == Lines::State::Making && lines->state(Line::Transcript).is == Lines::State::Making, "a plus makes both");
	QElapsedTimer t;
	t.start();
	while (lines->state(Line::Video).is == Lines::State::Making && t.elapsed() < 10000)
		QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
	check(lines->state(Line::Transcript).url == "https://share.vocalstack.com/makpd4kvjje4", "the transcript's address is there", lines->state(Line::Transcript).url);
	check(lines->state(Line::Video).url == "https://video.vocalstack.com/makpd4kvjje4", "and the video's", lines->state(Line::Video).url);
	check(QGuiApplication::clipboard()->text() == "https://video.vocalstack.com/makpd4kvjje4", "the one pressed is copied", QGuiApplication::clipboard()->text());
	settle();
	auto after = places(), was = before;
	for (auto *part : lines->findChildren<QAbstractButton *>()) {
		after.remove(part);
		was.remove(part);
	}
	check(moved(was, after).isEmpty(), "and nothing moves", moved(was, after).mid(0, 4).join("; "));
	for (int w : widths) {
		resizeTo(w, tall);
		// Its card: it stands at the page's end, out of the dock's own picture.
		lines->parentWidget()->parentWidget()->grab().save(outDir + "/" + scenarioName + QStringLiteral("-%1-last-made.png").arg(w));
	}
}

static void press(QWidget *w, int key)
{
	QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier), up(QEvent::KeyRelease, key, Qt::NoModifier);
	QCoreApplication::sendEvent(w, &down);
	QCoreApplication::sendEvent(w, &up);
	settle();
}

// The window that the (i) called `title` opens; null where it does not.
static QDialog *explain(const char *title)
{
	const QString name = inLanguage(title);
	ui::InfoButton *info = nullptr;
	for (ui::InfoButton *b : dock->findChildren<ui::InfoButton *>())
		if (b->isVisible() && plain(b->accessibleName()) == plain(name))
			info = b;
	check(info, QStringLiteral("an (i) says \"%1\"").arg(name));
	if (!info)
		return nullptr;
	info->click();
	settle();
	for (QWidget *top : QApplication::topLevelWidgets())
		if (auto *d = qobject_cast<QDialog *>(top); d && d->isVisible() && plain(d->windowTitle()) == plain(name))
			return d;
	check(false, QStringLiteral("it opens \"%1\"").arg(name));
	return nullptr;
}

// That window, over an OBS as small as they come (it opens over OBS's own
// window, not in the dock): its words and buttons whole, in English with
// nothing to scroll; closed by Escape, which gives the keys back to the (i).
static void explained(const char *title)
{
	resizeTo(800, 800);
	const QPointer<QDialog> d = explain(title); // gone once closed
	if (!d)
		return;
	QStringList cut;
	for (QLabel *l : d->findChildren<QLabel *>())
		if (l->isVisible() && (l->height() < l->heightForWidth(l->width()) || l->width() < l->minimumSizeHint().width()))
			cut << l->text();
	for (QPushButton *b : d->findChildren<QPushButton *>())
		if (b->isVisible() && (b->width() < b->sizeHint().width() || b->mapTo(d, QPoint(0, 0)).x() < 0 || b->mapTo(d, QPoint(b->width(), 0)).x() > d->width()))
			cut << b->text();
	check(cut.isEmpty(), QStringLiteral("\"%1\" is whole").arg(inLanguage(title)), cut.join("; "));
	for (QScrollArea *a : d->findChildren<QScrollArea *>())
		if (language.isEmpty())
			check(a->verticalScrollBar()->maximum() == 0, QStringLiteral("\"%1\" shows without scrolling").arg(inLanguage(title)),
			      QStringLiteral("%1 px more").arg(a->verticalScrollBar()->maximum()));
	d->grab().save(outDir + "/" + scenarioName + "-" + QString(title).toLower().replace(QRegularExpression("[^a-z0-9]+"), "-") + ".png");
	press(d, Qt::Key_Escape);
	auto *back = qobject_cast<ui::InfoButton *>(QApplication::focusWidget());
	check((!d || !d->isVisible()) && back && plain(back->accessibleName()) == plain(inLanguage(title)),
	      QStringLiteral("Escape closes it, and the keys are back on its (i)"));
}

// The spoken language: what it starts on ("" for Auto detect), that either
// choice moves nothing and cuts nothing at any width, that going to Auto
// detect and back keeps the language, by hand and by the arrow keys, that the
// list its button opens has languages only, and that the window beside its
// name is whole and changes the same choice.
static void spoken(const QString &starts, const QList<int> &widths, int tall)
{
	auto named = [](const QString &code) { return code.isEmpty() ? QStringLiteral("Auto detect") : code; };
	ui::SpokenChoice *field = spokenField();
	check(field, "the spoken language can be chosen");
	if (!field)
		return;
	check(field->value() == starts, QStringLiteral("the spoken language starts on %1").arg(named(starts)), "it is on " + named(field->value()));
	QRadioButton *one = nullptr, *any = nullptr;
	for (QRadioButton *b : field->findChildren<QRadioButton *>())
		(plain(b->accessibleName()) == plain(inLanguage("One language")) ? one : any) = b;
	check(one && any, "its two choices are radio buttons, by their names");
	if (!one || !any)
		return;
	check(!one->accessibleDescription().isEmpty() && !any->accessibleDescription().isEmpty(), "each says what it means to a screen reader");
	const QString language = field->language();
	const int widest = *std::max_element(widths.begin(), widths.end());
	for (int w : widths) {
		resizeTo(w, tall);
		check(field->cut().isEmpty(), QStringLiteral("at %1 px: the spoken language's words are whole").arg(w), field->cut().join("; "));
		one->click();
		settle();
		for (QRadioButton *b : {any, one}) {
			const auto before = places();
			b->click();
			settle();
			const QStringList what = moved(before, places());
			const QString want = b == one ? language : QString();
			check(field->value() == want && what.isEmpty(), QStringLiteral("at %1 px: choosing %2 moves nothing").arg(w).arg(b == one ? "One language" : "Auto detect"),
			      field->value() == want ? what.mid(0, 4).join("; ") : "it is on " + named(field->value()));
			picture(QStringLiteral("%1-spoken-%2").arg(w).arg(b == one ? "one" : "auto"));
		}
	}
	resizeTo(widest, tall);
	host->activateWindow();
	one->setFocus(Qt::TabFocusReason);
	settle();
	check(one->hasFocus(), "the choice takes the keyboard");
	press(one, Qt::Key_Down);
	check(field->value().isEmpty() && any->hasFocus(), "an arrow key chooses Auto detect", "it is on " + named(field->value()));
	picture("spoken-focus-auto");
	press(any, Qt::Key_Up);
	check(field->value() == language && one->hasFocus(), "and back, with the same language", "it is on " + named(field->value()));
	picture("spoken-focus-one");
	check(field->languageButton()->focusPolicy() & Qt::TabFocus, "Tab reaches the language's button");

	// The bars by Auto detect's wait rise when it is chosen, once, and rest; and
	// are up at once where the system asks for less motion.
	auto after = [field](int ms) {
		for (QElapsedTimer t = [] { QElapsedTimer n; n.start(); return n; }(); t.elapsed() < ms;)
			QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
		return field->grab().toImage();
	};
	// Each in a statement of its own: in one expression the compiler chooses
	// which picture is taken first.
	ui::setStill(false);
	any->click();
	const QImage begins = after(0), risen = after(1000), rests = after(300);
	check(begins != risen, "chosen, the bars of the wait rise");
	check(risen == rests, "and rest");
	// Not chosen it says no wait: known or not, it is the same.
	one->click();
	const QImage other = after(0);
	check(after(400) == other, "not chosen, nothing of it moves");
	field->setWaits(false);
	const QImage otherKnown = after(0);
	field->setWaits(true);
	check(other == otherKnown && other == after(0), "and it says no wait");
	ui::setStill(true);
	any->click();
	const QImage stands = after(0);
	check(stands == risen, "asked for less motion, they are up at once");
	// While captions run and the language is known there is no wait to say; its
	// place stays.
	const auto withWait = places();
	const int high = field->height();
	field->setWaits(false);
	settle();
	const QImage known = after(0);
	check(known != risen && field->height() == high && moved(withWait, places()).isEmpty(), "the language known, the wait goes and nothing moves");
	picture("spoken-known");
	field->setWaits(true);
	const QImage again = after(0);
	check(again == risen, "and comes back as it was");
	ui::setStill(false);
	one->click();
	settle();

	// The pictures of flags, as on Windows and Linux.
	ui::setFlagPictures(true);
	field->update();
	picture("spoken-flag-pictures");
#ifdef Q_OS_MACOS
	ui::setFlagPictures(false);
	field->update();
#endif

	// Its list, from Auto detect: languages only; one picked is One language.
	any->click();
	settle();
	static_cast<QAbstractButton *>(field->languageButton())->click();
	settle();
	QDialog *list = nullptr;
	for (QWidget *top : QApplication::topLevelWidgets())
		if (auto *d = qobject_cast<QDialog *>(top); d && d->isVisible())
			list = d;
	check(list, "the language's button opens the list of languages");
	if (list) {
		check(!saidBy(list).contains(plain(inLanguage("Auto detect"))), "the list has languages only");
		list->grab().save(outDir + "/" + scenarioName + "-spoken-list.png");
		check(field->value().isEmpty(), "opening it chooses nothing");
		list->close();
		settle();
	}
	one->click();
	settle();

	// The window that the (i) beside its name opens: it keeps the choice, or
	// makes the other one, and nothing else.
	explained("Which language will people speak?");
	resizeTo(widest, tall);
	for (QRadioButton *now : {one, any}) {
		now->click();
		settle();
		const bool automatic = now == any;
		for (bool change : {false, true}) {
			QDialog *info = explain("Which language will people speak?");
			if (!info)
				break;
			const QString words = inLanguage(change ? (automatic ? "Use One language" : "Use Auto detect") : (automatic ? "Keep Auto detect" : "Keep One language"));
			QPushButton *button = nullptr;
			for (QPushButton *b : info->findChildren<QPushButton *>())
				if (plain(b->text()) == plain(words))
					button = b;
			check(button, QStringLiteral("the window has a button \"%1\"").arg(words));
			if (button)
				button->click();
			settle();
			const QString want = automatic != change ? QString() : language;
			check(button && field->value() == want && field->language() == language,
			      QStringLiteral("\"%1\" leaves it on %2").arg(words, named(want)), "it is on " + named(field->value()));
		}
	}
	resizeTo(widest, tall);
	if (starts.isEmpty())
		any->click();
	settle();
}

// Broadcasts chosen one after the other, and the spoken language after each: a
// broadcast's own becomes the dock's, one without leaves it.
static void chooseBroadcasts(const QJsonArray &picks)
{
	for (const QJsonValue v : picks) {
		const QString name = v.toObject().value("broadcast").toString(), want = v.toObject().value("spoken").toString();
		QComboBox *box = nullptr;
		for (QComboBox *b : dock->findChildren<QComboBox *>())
			if (b->isVisible() && b->findText(name) >= 0)
				box = b;
		check(box, QStringLiteral("the broadcast \"%1\" can be chosen").arg(name));
		if (!box)
			continue;
		box->setCurrentIndex(box->findText(name));
		emit box->activated(box->currentIndex());
		settle();
		const QString is = spokenField() ? spokenField()->value() : QStringLiteral("nothing");
		check(is == want, QStringLiteral("with \"%1\" chosen, the spoken language is %2").arg(name, want), "it is \"" + is + "\"");
	}
}

static int run(const QJsonObject &all, const QJsonObject &scenario)
{
	// The narrowest the dock must fit in: on a system whose letters come out
	// wider (minimumWidthOn, by QSysInfo::kernelType(): "linux", "darwin"),
	// the width given for it.
	int minimum = all.value("minimumWidthOn").toObject().value(QSysInfo::kernelType()).toInt(all.value("minimumWidth").toInt(228));
	// And in a language whose letters are not in the test's own typeface,
	// drawn in whichever one this system has for them: `allowance` px more.
	// Not where the languages are named by hand: there it is measured as is.
	if (!qEnvironmentVariableIsSet("DOCK_TEST_LANGUAGES"))
		for (const QJsonValue v : all.value("languages").toArray())
			if (v.toObject().value("locale").toString() == language) {
				minimum += v.toObject().value("allowance").toInt();
				break;
			}
	const int tall = all.value("height").toInt(1500);
	QList<int> widths;
	for (const QJsonValue v : all.value("widths").toArray())
		if (!widths.contains(qMax(v.toInt(), minimum)))
			widths << qMax(v.toInt(), minimum);
	const int widest = *std::max_element(widths.begin(), widths.end());

	for (const QJsonValue v : scenario.value("open").toArray()) {
		resizeTo(widest, tall);
		check(click(inLanguage(v.toString())), QStringLiteral("\"%1\" is there to click").arg(inLanguage(v.toString())));
	}

	// 1. How narrow the dock can be, and that it is as wide as it is made.
	for (int w : widths) {
		resizeTo(w, tall);
		const int asks = qMax(dock->minimumSizeHint().width(), host->minimumSizeHint().width());
		check(asks <= minimum && host->width() == w,
		      QStringLiteral("at %1 px: the dock asks for no more than %2 px, and is as wide as it is made").arg(w).arg(minimum),
		      QStringLiteral("it asks for %1 and is %2 wide%3").arg(asks).arg(host->width()).arg(asks > minimum ? widestParts(dock, minimum) : QString()));
		picture(QString::number(w));
	}

	// 2. What it says, where nothing is shortened.
	resizeTo(widest, tall);
	const QSet<QString> said = saidBy(dock);
	auto near = [&said](const QString &want) {
		QStringList close;
		const QString first = want.section(' ', 0, 0);
		for (const QString &s : said)
			if (s.contains(first, Qt::CaseInsensitive) && s.size() < 80)
				close << "\"" + s + "\"";
		close.sort();
		return close.isEmpty() ? QStringLiteral("nothing like it shows") : QStringLiteral("it does say ") + close.join(", ");
	};
	for (const QJsonValue v : scenario.value("says").toArray()) {
		const QString words = inLanguage(v.toString());
		// In a language, only what its file translates: the rest is put
		// together from parts (Translate: English) or is not the dock's own.
		if (!language.isEmpty() && words == v.toString())
			continue;
		check(said.contains(words), QStringLiteral("it says \"%1\"").arg(words), said.contains(words) ? QString() : near(words));
		if (!language.isEmpty())
			check(!said.contains(v.toString()), QStringLiteral("it does not say \"%1\" in English").arg(v.toString()));
	}
	for (const QJsonValue v : scenario.value("saysNot").toArray())
		check(!said.contains(inLanguage(v.toString())), QStringLiteral("it does not say \"%1\"").arg(inLanguage(v.toString())));
	if (qEnvironmentVariableIsSet("DOCK_TEST_LIST")) {
		QStringList listed = said.values();
		listed.sort();
		for (const QString &s : listed)
			note("says: " + s.left(120));
	}

	for (const ui::NameLine *l : dock->findChildren<ui::NameLine *>())
		if (l->isVisible())
			check(l->pictured(), QStringLiteral("\"%1\" has its picture").arg(l->name()->text()));

	if (scenario.value("addresses").toBool())
		addresses(widths, tall);
	if (scenario.contains("ended"))
		lastTranscript(scenario.value("ended").toString(), widths, tall);
	flick(scenario.value("switches").toArray(), widths, tall);

	if (scenario.contains("spoken")) {
		QString starts = scenario.value("spoken").toString();
		if (starts == "OBS's") // the language OBS is in
			starts = one_language(QString(), language.isEmpty() ? QStringLiteral("en-US") : language, {});
		spoken(starts, widths, tall);
	}
	chooseBroadcasts(scenario.value("choose").toArray());
	for (const QJsonValue v : scenario.value("explains").toArray())
		explained(v.toString().toUtf8().constData());
	resizeTo(widest, tall);

	// 3. The cards, at the dock's narrowest.
	resizeTo(minimum, tall);
	QStringList wide;
	const QStringList cards = cutInCards(dock, &wide);
	// Words may be shortened there, but the cards themselves end where the
	// dock does: a word too long for the narrowest dock (as a translation's
	// may be) would push their right edge out of sight.
	check(wide.isEmpty(), QStringLiteral("at %1 px: the cards are no wider than the dock shows").arg(minimum), wide.join("; "));
	if (all.value("cardsFitAtMinimum").toBool())
		check(cards.isEmpty(), QStringLiteral("at %1 px: no card is cut").arg(minimum), cards.mid(0, 6).join("; "));
	else
		note(QStringLiteral("at %1 px: %2 cut in the cards (not held against it: cardsFitAtMinimum is off)%3")
			     .arg(minimum)
			     .arg(cards.size())
			     .arg(cards.isEmpty() ? QString() : ": " + cards.mid(0, 4).join("; ")));

	// 4. The Start/Stop row, in each of its states.
	const QJsonObject rowSpec = scenario.value("startRow").toObject();
	if (!rowSpec.isEmpty()) {
		const QString startWords = inLanguage(rowSpec.value("start").toString());
		auto *panel = dock->findChild<StartPanel *>();
		if (!panel) {
			check(false, "the dock has a start panel");
			return failures;
		}
		const bool wasFollowing = panel->follow();
		QMap<int, QMap<int, int>> heights; // width -> state -> the row's height
		for (int w : widths) {
			resizeTo(w, tall);
			int state = 0;
			for (const RowState &s : ROW_STATES) {
				panel->setFollow(s.follow);
				panel->setObsBusy(false);
				panel->setPhase(s.phase);
				if (s.phase == startview::Phase::Live)
					panel->setLive("live", s.secs);
				settle();
				QWidget *row = startRow(panel, startWords);
				if (!row) {
					check(false, QStringLiteral("at %1 px, %2: the Start/Stop row shows").arg(w).arg(s.name));
					state++;
					continue;
				}
				heights[w][state] = row->height();
				const int asks = qMax(dock->minimumSizeHint().width(), host->minimumSizeHint().width());
				if (asks > minimum || host->width() != w)
					check(false, QStringLiteral("at %1 px, %2: the dock still asks for no more than %3 px").arg(w).arg(s.name).arg(minimum),
					      QStringLiteral("it asks for %1 and is %2 wide").arg(asks).arg(host->width()));
				if (w == minimum) {
					const QStringList cut = cutInRow(row, dock);
					check(cut.isEmpty(), QStringLiteral("at %1 px, %2: nothing in the Start/Stop row is cut").arg(w).arg(s.name),
					      cut.join("; "));
				}
				// In a language, the row is pictured at every width: its words differ.
				if (w == minimum || !language.isEmpty())
					picture(QStringLiteral("%1-row-%2").arg(w).arg(QString(s.name).replace(QRegularExpression("[^a-z0-9]+"), "-")));
				state++;
			}
		}
		QSet<int> every;
		for (int w : widths) {
			QStringList parts;
			QSet<int> distinct;
			int state = 0;
			for (const RowState &s : ROW_STATES) {
				if (heights[w].contains(state)) {
					parts << QStringLiteral("%1 %2").arg(s.name).arg(heights[w][state]);
					distinct << heights[w][state];
					every << heights[w][state];
				}
				state++;
			}
			check(distinct.size() == 1, QStringLiteral("at %1 px: the Start/Stop row is one height idle, connecting, running and stopping").arg(w),
			      parts.join(", "));
		}
		check(every.size() == 1, "the Start/Stop row is the same height at every width");
		// Idle as the settings have it, and the words that go with it.
		panel->setPhase(startview::Phase::Idle);
		panel->setFollow(false);
		resizeTo(widest, tall);
		check(saidBy(panel).contains(startWords), QStringLiteral("idle, the row says \"%1\"").arg(startWords));
		for (const QJsonValue v : rowSpec.value("states").toArray()) {
			const QJsonObject want = v.toObject();
			const QString name = want.value("state").toString();
			bool known = false;
			for (const RowState &s : ROW_STATES) {
				if (name != QLatin1String(s.name))
					continue;
				known = true;
				panel->setFollow(s.follow);
				panel->setPhase(s.phase);
				if (s.phase == startview::Phase::Live)
					panel->setLive("live", s.secs);
				settle();
				const QSet<QString> rowSays = saidBy(panel);
				QStringList listed = rowSays.values();
				listed.sort();
				for (const QJsonValue word : want.value("says").toArray())
					check(rowSays.contains(inLanguage(word.toString())),
					      QStringLiteral("%1, the row says \"%2\"").arg(name, inLanguage(word.toString())),
					      rowSays.contains(inLanguage(word.toString())) ? QString() : "it says " + listed.join(" | "));
			}
			check(known, QStringLiteral("\"%1\" is a state of the row this test knows").arg(name));
		}
		panel->setPhase(startview::Phase::Idle);
		panel->setFollow(wasFollowing);
		settle();
	}
	return failures;
}

int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	ui::setStill(false); // however this machine is set
	const QStringList args = app.arguments();
	if (args.size() < 4) {
		std::fprintf(stderr, "usage: dock-test <scenarios.json> <scenario name> <out folder> [OBS locale [rtl]]\n");
		return 2;
	}
	language = args.value(4);
	const bool rightToLeft = args.value(5) == QLatin1String("rtl");
	QFile file(args[1]);
	if (!file.open(QIODevice::ReadOnly)) {
		std::fprintf(stderr, "dock-test: cannot read %s\n", args[1].toUtf8().constData());
		return 2;
	}
	const QJsonObject all = QJsonDocument::fromJson(file.readAll()).object();
	scenarioName = args[2];
	outDir = args[3];
	QDir().mkpath(outDir);
	QJsonObject scenario;
	for (const QJsonValue v : all.value("scenarios").toArray())
		if (v.toObject().value("name").toString() == scenarioName)
			scenario = v.toObject();
	if (scenario.isEmpty()) {
		std::fprintf(stderr, "dock-test: no scenario \"%s\" in %s\n", scenarioName.toUtf8().constData(), args[1].toUtf8().constData());
		return 2;
	}
	configDir = qgetenv("DOCK_TEST_CONFIG");
	const QString english = QString::fromUtf8(qgetenv("DOCK_TEST_LOCALE"));
	loadLocale(english);
	if (!language.isEmpty()) {
		// As OBS does for a language chosen in its settings: its numbers and
		// dates, the plugin's own locale file over the English one, and the
		// interface's translations (src/translator.cpp).
		const QDir locales = QFileInfo(english).dir();
		loadLocale(locales.filePath(language + ".ini"));
		QLocale::setDefault(QLocale(QString(language).replace('-', '_')));
		install_translations(language, QFileInfo(locales.path()).path());
		if (translations_locale().isEmpty()) {
			std::fprintf(stderr, "dock-test: no translations for %s in %s\n", language.toUtf8().constData(),
				     QFileInfo(locales.path()).path().toUtf8().constData());
			return 2;
		}
		scenarioName += "." + language + (rightToLeft ? "-rtl" : "");
	}
	if (rightToLeft)
		QApplication::setLayoutDirection(Qt::RightToLeft);

	// As OBS's own window: its style, near its dark theme's colours, its typeface.
	QApplication::setStyle(QStyleFactory::create("Fusion"));
	QPalette pal;
	pal.setColor(QPalette::Window, QColor("#1d1f26"));
	pal.setColor(QPalette::WindowText, QColor("#fefefe"));
	pal.setColor(QPalette::Base, QColor("#13141a"));
	pal.setColor(QPalette::AlternateBase, QColor("#272a33"));
	pal.setColor(QPalette::Text, QColor("#fefefe"));
	pal.setColor(QPalette::Button, QColor("#3c404d"));
	pal.setColor(QPalette::ButtonText, QColor("#fefefe"));
	pal.setColor(QPalette::ToolTipBase, QColor("#3c404d"));
	pal.setColor(QPalette::ToolTipText, QColor("#fefefe"));
	pal.setColor(QPalette::Highlight, QColor("#284cb8"));
	pal.setColor(QPalette::HighlightedText, QColor("#fefefe"));
	pal.setColor(QPalette::PlaceholderText, QColor("#8f93a3"));
	QApplication::setPalette(pal);
	const QString fonts = QString::fromUtf8(qgetenv("DOCK_TEST_FONTS"));
	int loaded = 0;
	for (const char *f : {"OpenSans-Regular.ttf", "OpenSans-Bold.ttf", "OpenSans-Italic.ttf"})
		if (QFontDatabase::addApplicationFont(fonts + "/" + f) >= 0)
			loaded++;
	if (loaded != 3) {
		std::fprintf(stderr, "dock-test: Open Sans is not in %s (tests/fetch-obs-source.sh puts it under .deps)\n", fonts.toUtf8().constData());
		return 2;
	}
	// In pixels, so the letters are the same size whatever this screen's
	// resolution is said to be; and unhinted, so they are as wide on Linux
	// (FreeType) as on macOS, which never hints.
	QFont font(QStringLiteral("Open Sans"));
	font.setPixelSize(all.value("fontPixelSize").toInt(16));
	font.setHintingPreference(QFont::PreferNoHinting);
	QApplication::setFont(font);
	std::printf("     scenario %s: Qt %s, %s %d px, screen at %.0f dpi\n", scenarioName.toUtf8().constData(), qVersion(),
		    QFontInfo(font).family().toUtf8().constData(), QFontInfo(font).pixelSize(),
		    QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->logicalDotsPerInch() : 0.0);

	if (!obs_startup(language.isEmpty() ? "en-US" : language.toUtf8().constData(), nullptr, nullptr)) {
		std::fprintf(stderr, "dock-test: obs_startup failed\n");
		return 2;
	}

	host = new QWidget;
	auto *box = new QVBoxLayout(host);
	box->setContentsMargins(0, 0, 0, 0);
	dock = new Dock;
	box->addWidget(dock);
	host->resize(340, all.value("height").toInt(1500));
	host->show();

	// Once the dock has what it asks the API for at the start: when what it
	// says has stopped changing for a while.
	auto *watch = new QTimer(host);
	auto *since = new QElapsedTimer;
	auto *steady = new QElapsedTimer;
	auto *last = new QSet<QString>;
	since->start();
	steady->start();
	QObject::connect(watch, &QTimer::timeout, host, [=]() {
		const QSet<QString> now = saidBy(dock);
		if (now != *last) {
			*last = now;
			steady->restart();
		}
		// And, where nothing is to be opened first, once it says what it is
		// to say: an answer may take longer than that to come, on a machine
		// with other things to do.
		bool waiting = since->elapsed() < 800 || steady->elapsed() < 600;
		if (scenario.value("open").toArray().isEmpty())
			for (const QJsonValue v : scenario.value("says").toArray()) {
				const QString words = inLanguage(v.toString());
				if (language.isEmpty() || words != v.toString())
					waiting = waiting || !now.contains(words);
			}
		if (waiting && since->elapsed() < 10000)
			return;
		watch->stop();
		run(all, scenario);
		std::printf("     scenario %s: %d passed, %d failed\n", scenarioName.toUtf8().constData(), passes, failures);
		std::fflush(stdout);
		// Left without unwinding: OBS's own library is not shut down in step
		// with a window that never was OBS's.
		std::_Exit(failures ? 1 : 0);
	});
	watch->start(100);
	return app.exec();
}
