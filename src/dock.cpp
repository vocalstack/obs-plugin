#include "dock.hpp"

#include "api.hpp"
#include "auth-panel.hpp"
#include "caption-overlay.hpp"
#include "caption-feeds.hpp"
#include "captions-strip.hpp"
#include "caption-track.hpp"
#include "caption-plan.hpp"
#include "captions-guide.hpp"
#include "connect-login.hpp"
#include "connect-url.hpp"
#include "counted.hpp"
#include "cc-languages.hpp"
#include "language-picker.hpp"
#include "cc608.hpp"
#include "scene-sources.hpp"
#include "social-buttons.hpp"
#include "stream-captions.hpp"
#include "stream-link.hpp"
#include "subtitles.hpp"
#include "transcript-panel.hpp"
#include "translator.hpp"
#include "start-panel.hpp"
#include "ui.hpp"
#include "updater.hpp"
#include "warm-ping.hpp"
#include "saved-workspaces.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>
#include <util/config-file.h>

#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QCompleter>
#include <QDateTime>
#include <QDesktopServices>
#include <QDockWidget>
#include <QEvent>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHostInfo>
#include <QJsonArray>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStandardItemModel>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUrlQuery>
#include <QWidgetAction>
#include <QUuid>
#include <QVBoxLayout>

#include <cstring>
#include <algorithm>
#include <initializer_list>

using ui::GAP_FIELD;
using ui::GAP_LABEL;
using ui::GAP_SECTION;
// Between the main page's sections (BROADCAST, SPOKEN LANGUAGE, SEND, AUDIO,
// CAPTIONS): more than a field's gap, so each reads as its own group.
static constexpr int MAIN_SECTION_GAP = 28;
// Inside an INPUT or OUTPUT panel: its padding, and the gap between its fields.
static constexpr int PANEL_PAD = 14, PANEL_FIELD_GAP = 20;
// More options' panel: its padding at the sides, and in a dock too narrow
// for what it holds with that.
static constexpr int MORE_PAD = 12, MORE_PAD_NARROW = 8;

// INPUT, OUTPUT: a bordered panel, its name at the top, holding fields.
// Returns the panel; `body` is where its fields go.
static QFrame *section_panel(const QString &title, QVBoxLayout *&body)
{
	auto *panel = new QFrame;
	panel->setProperty("role", "section");
	auto *pv = new QVBoxLayout(panel);
	pv->setContentsMargins(PANEL_PAD, PANEL_PAD - 2, PANEL_PAD, PANEL_PAD);
	pv->setSpacing(0);
	QLabel *name = ui::eyebrow(title);
	name->setProperty("role", "sectiontitle");
	QFont f = name->font();
	f.setWeight(QFont::Bold);
	f.setLetterSpacing(QFont::AbsoluteSpacing, letter_space(1.2));
	name->setFont(f);
	pv->addWidget(name);
	body = pv;
	return panel;
}

// A panel's name with an (i) beside it: the guide to what the panel holds.
static void heading_info(QVBoxLayout *body, ui::InfoButton *info)
{
	QWidget *title = body->itemAt(0)->widget();
	body->removeWidget(title);
	auto *head = new QHBoxLayout;
	head->setContentsMargins(0, 0, 0, 0);
	head->setSpacing(6);
	head->addWidget(title);
	head->addWidget(info, 0, Qt::AlignVCenter);
	head->addStretch(1);
	body->insertLayout(0, head);
}
// Sign in and create an account in the dock (AuthPanel), on since the
// app sign-in API took "VocalStack for OBS" in production
// (2026-12-07); the browser sign-in stays for Google and company SSO.
static constexpr bool NATIVE_SIGN_IN = true;
// The credit warning, once one of its buttons opened the Dashboard: GET
// /v1/billing is read again this often (as the stream to VocalStack is
// looked at), for this long or until credit arrives.
static constexpr int CREDIT_AFTER_CLICK_MS = 5000;
static constexpr qint64 CREDIT_AFTER_CLICK_FOR_MS = 10 * 60 * 1000;
// What a credit warning does beyond the amber or red row and the flash of
// OBS's taskbar button or Dock icon: bring a hidden dock forward, or put a
// small box on OBS's window as a suspension does. Still to be decided: off.
enum class CreditWarningExtra { Off, ShowDock, BoxOnObs };
static constexpr CreditWarningExtra CREDIT_WARNING_EXTRA = CreditWarningExtra::Off;
static_assert(CC_CHECKED_ROLE == ui::CheckedRole && CC_SECTION_ROLE == ui::SectionRole,
	      "cc-languages.hpp's roles are ui.hpp's");

// Where an update is read about and downloaded by hand: the plugin's page
// on the VocalStack website.
static const char *PLUGIN_PAGE = "https://vocalstack.com/obs-studio-transcription-plugin/";
// Items of the broadcast list that are not broadcasts.
static const char *NEW_BROADCAST = "__new__";
static const char *LOADING = "__loading__";
// The stream captions list's first item.
// The list is asked for again when it opens, at most this often.
static const qint64 BROADCASTS_FRESH_MS = 10000;

// A link inside rich text, in the theme's brand colour (set again when the
// theme changes).
static QString anchor(const QWidget *w, const QString &href, const QString &text)
{
	return QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:none;\">%3</a>")
		.arg(href.toHtmlEscaped(), ui::Theme::of(w).brand, text.toHtmlEscaped());
}

static void set_level(QLabel *label, const char *level)
{
	if (label->property("level").toString() == QLatin1String(level))
		return;
	label->setProperty("level", level);
	ui::repolish(label);
}

static const char *level_name(Session::Level level)
{
	return level == Session::Level::Error ? "error" : level == Session::Level::Warn ? "warn" : "";
}

// What Detect speakers' "When needed" means, on hover.
static QString speakers_tip()
{
	return Dock::tr("When needed: speaker names appear once more than one speaker is heard.");
}

// Detect speakers' three choices as pills, in the dock and as a broadcast's
// default. Close-set, so the three fit the panel in a narrow dock.
static ui::Segmented *speakers_switch()
{
	auto *pills = new ui::Segmented;
	pills->setDense(true);
	pills->addOption(Dock::tr("When needed"), QStringLiteral("auto"), speakers_tip());
	pills->addOption(Dock::tr("Always"), QStringLiteral("on"));
	pills->addOption(Dock::tr("Off"), QStringLiteral("off"));
	return pills;
}

// `value` chosen in it; Off for none, or one it doesn't know.
static void set_speakers(ui::Segmented *pills, const QString &value)
{
	const bool known = value == QLatin1String("auto") || value == QLatin1String("on");
	pills->setValue(known ? value : QStringLiteral("off"));
}

// On video's Translate, on hover: what it sets.
static QString translate_tip()
{
	return Dock::tr("Translates the captions on your video and in My preview.");
}

// A page that scrolls when the dock is short, and is as wide whether or not
// it does: the scroll bar has a gutter of its own at the right, there with
// or without the bar, so the bar appearing (More options opened, a long
// note) moves nothing sideways. The area's own bar is never shown; one that
// follows it stands in the gutter. The page's width never goes by its
// height, then: with a page whose height goes by its width (words that
// wrap, rows that fold in a narrow dock), a bar that took room from the page
// as it came could make it come and go without end.
namespace {
class GutterScrollArea : public QScrollArea {
public:
	GutterScrollArea() : bar(new QScrollBar(Qt::Vertical, this))
	{
		setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		QScrollBar *own = verticalScrollBar();
		connect(own, &QScrollBar::rangeChanged, this, [this](int, int) { follow(); });
		connect(own, &QScrollBar::valueChanged, bar, &QScrollBar::setValue);
		connect(bar, &QScrollBar::valueChanged, own, &QScrollBar::setValue);
		bar->hide();
	}

protected:
	void showEvent(QShowEvent *event) override
	{
		QScrollArea::showEvent(event);
		follow();
	}
	void resizeEvent(QResizeEvent *event) override
	{
		QScrollArea::resizeEvent(event);
		follow();
	}
	void changeEvent(QEvent *event) override
	{
		QScrollArea::changeEvent(event);
		if (event->type() == QEvent::StyleChange)
			follow(); // a bar of another width
	}

private:
	// The gutter as wide as the bar, and the bar in it as the area's own
	// stands: its range, its step and where it is; there only while there
	// is something to scroll.
	void follow()
	{
		const int gutter = bar->sizeHint().width();
		// At the page's end: its left where the interface runs right to left.
		const bool atLeft = layoutDirection() == Qt::RightToLeft;
		if (viewportMargins() != QMargins(atLeft ? gutter : 0, 0, atLeft ? 0 : gutter, 0))
			setViewportMargins(atLeft ? gutter : 0, 0, atLeft ? 0 : gutter, 0);
		const QScrollBar *own = verticalScrollBar();
		bar->setGeometry(atLeft ? 0 : width() - gutter, 0, gutter, height());
		bar->setRange(own->minimum(), own->maximum());
		bar->setPageStep(own->pageStep());
		bar->setSingleStep(own->singleStep());
		bar->setValue(own->value());
		bar->setVisible(own->maximum() > own->minimum());
	}
	QScrollBar *bar;
};

// A callout's buttons side by side where they fit, else on rows of their
// own, each as wide as its words: none is cut in a narrow dock.
class ButtonRows : public QWidget {
public:
	void add(QWidget *button)
	{
		button->setParent(this);
		items << button;
	}
	// After a button was shown or hidden.
	void refit()
	{
		updateGeometry();
		place(width(), true);
	}
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int w) const override { return place(w, false); }
	QSize sizeHint() const override
	{
		int w = 0, h = 0;
		for (QWidget *b : items)
			if (!b->isHidden()) {
				const QSize s = b->sizeHint();
				w += (w ? GAP : 0) + s.width();
				h = qMax(h, s.height());
			}
		return QSize(w, h);
	}
	QSize minimumSizeHint() const override
	{
		int w = 0, h = 0;
		for (QWidget *b : items)
			if (!b->isHidden()) {
				const QSize s = b->sizeHint();
				w = qMax(w, s.width());
				h = qMax(h, s.height());
			}
		return QSize(w, h);
	}

protected:
	void resizeEvent(QResizeEvent *) override { place(width(), true); }

private:
	static constexpr int GAP = 6;
	// The height the buttons take in `width`; `move` puts them there.
	int place(int width, bool move) const
	{
		int x = 0, y = 0, row = 0;
		for (QWidget *b : items) {
			if (b->isHidden())
				continue;
			const QSize s = b->sizeHint();
			if (x > 0 && x + s.width() > width) {
				x = 0;
				y += row + GAP;
				row = 0;
			}
			if (move)
				b->setGeometry(layoutDirection() == Qt::RightToLeft ? width - x - s.width() : x, y, s.width(), s.height());
			x += s.width() + GAP;
			row = qMax(row, s.height());
		}
		return y + row;
	}
	QList<QWidget *> items;
};
} // namespace

static QScrollArea *scrolling(QWidget *content)
{
	auto *area = new GutterScrollArea;
	area->setWidget(content);
	area->setWidgetResizable(true);
	area->setFrameShape(QFrame::NoFrame);
	area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	area->setProperty("role", "page");
	return area;
}

// The computer's name, without macOS's .local.
static QString host_name()
{
	QString host = QHostInfo::localHostName();
	if (host.endsWith(".local"))
		host.chop(6);
	return host;
}

// "42 min", "1 h 05 min", "40 s".
static QString duration_text(qint64 secs)
{
	if (secs < 60)
		return Dock::tr("%1 s").arg(secs);
	if (secs < 3600)
		return Dock::tr("%1 min").arg(secs / 60);
	return Dock::tr("%1 h %2 min").arg(secs / 3600).arg((secs / 60) % 60, 2, 10, QChar('0'));
}

// Where the session is, as the start panel shows it.
static startview::Phase start_phase(Session::State s)
{
	return s == Session::State::Idle	 ? startview::Phase::Idle
	       : s == Session::State::Stopping	 ? startview::Phase::Stopping
	       : s == Session::State::Starting ? startview::Phase::Starting
					       : startview::Phase::Live;
}

// An open language picker (a window of OBS's, not the dock's) goes with
// the dock: its pick has nowhere to go.
Dock::~Dock()
{
	for (QDialog *picker : {spokenPicker.data(), translatePicker.data(), ccPicker.data(), linkPicker.data()})
		if (picker)
			delete picker;
}

Dock::Dock(QWidget *parent)
	: QWidget(parent),
	  api(new Api(this)),
	  settings(Settings::load()),
	  session(new Session(api, &settings, this)),
	  login(new ConnectLogin(api, this)),
	  workspaceLogin(new ConnectLogin(api, this)),
	  updater(new Updater(api, this)),
	  pages(new QStackedWidget(this))
{
	// The saved choices already reflect the saved broadcast: its defaults
	// are taken when a broadcast is chosen, not again at every OBS start
	// (that undid a Detect speakers or language picked here since).
	appliedBroadcastId = settings.broadcastId;
	// The scene's caption sources and the stream's captions take theirs
	// from the session's feeds.
	SceneHub::instance()->setFeeds(session->captionFeeds());
	streamCaptions = new StreamCaptions(session->captionFeeds(), this);
	{
		// CC in the Default CC language.
		const CaptionPlan plan = captionPlan();
		streamCaptions->configure(plan.cc, plan.ccLanguage);
	}
	subtitles = new RecordingSubtitles(api, &settings, this);
	connect(session, &Session::live, subtitles, &RecordingSubtitles::transcriptionLive);
	connect(session, &Session::ended, subtitles, &RecordingSubtitles::transcriptionEnded);
	// The next transcription starts in the language this one was in.
	connect(session, &Session::ended, this, [this](const QString &id) {
		justEnded = id;
		updateLinks();
		lastLanguage.sessionEnded();
		QTimer::singleShot(10000, this, [this]() { lookAfterEnd(false); });
		QTimer::singleShot(60000, this, [this]() { lookAfterEnd(true); });
	});
	lastLanguage.seen = settings.lastLanguageSeen;
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(ui::MARGIN, ui::MARGIN, ui::MARGIN, ui::MARGIN);
	layout->setSpacing(0);
	layout->addSpacing(8);
	auto *head = new QHBoxLayout;
	head->setSpacing(0);
	// The workspace at the left: what the dock works in, and the menu to
	// switch it. Signed in only.
	workspaceButton = new ui::WorkspaceButton;
	workspaceButton->hide();
	connect(workspaceButton, &QAbstractButton::clicked, this, &Dock::openWorkspaceMenu);
	head->addWidget(workspaceButton, 0, Qt::AlignVCenter);
	head->addStretch(1);
	head->addSpacing(6);
	// Navigation, not an action: quiet, so the eye goes to the form.
	dashboardLink = ui::linkButton(tr("Dashboard ↗"), nullptr, "muted");
	dashboardLink->setToolTip(tr("Open the VocalStack dashboard"));
	// While transcribing, straight to that transcription's live page.
	connect(dashboardLink, &QToolButton::clicked, this, [this]() {
		const bool live = session->state() != Session::State::Idle && !settings.transcriptionId.isEmpty();
		QDesktopServices::openUrl(QUrl(api->appBase() + (live ? "/transcriptions/" + settings.transcriptionId + "/live" : QString())));
	});
	head->addWidget(dashboardLink, 0, Qt::AlignVCenter);
	head->addSpacing(2);
	settingsGear = new ui::IconButton(QStringLiteral("gear"), tr("Settings"));
	settingsGear->setCheckable(true);
	settingsGear->hide();
	// Checked follows the page, not the click.
	connect(settingsGear, &QAbstractButton::clicked, this, [this]() { toggleSettings(); });
	head->addWidget(settingsGear, 0, Qt::AlignVCenter);
	layout->addLayout(head);
	// A change of workspace waiting in the browser (Cancel), or why it
	// did not happen: under the header, on every page.
	workspaceStatusBox = new QWidget;
	auto *statusBox = new QVBoxLayout(workspaceStatusBox);
	statusBox->setContentsMargins(0, 12, 0, 0);
	workspaceStatus = new ui::Callout;
	connect(workspaceStatus, &ui::Callout::linkActivated, this, [this](const QString &link) {
		if ((link == QLatin1String("cancel") && changingWorkspace) || link == QLatin1String("add"))
			addWorkspace();
	});
	connect(workspaceStatus, &ui::Callout::dismissed, this, [this]() {
		workspaceError.clear();
		showWorkspace();
	});
	statusBox->addWidget(workspaceStatus);
	workspaceStatusBox->hide();
	layout->addWidget(workspaceStatusBox);
	layout->addSpacing(GAP_SECTION);
	layout->addWidget(pages, 1);

	if (!settings.workspaceIconVersion.isEmpty() &&
	    !workspaceIcon.loadFromData(Settings::loadWorkspaceIcon(settings.workspace.id)))
		settings.workspaceIconVersion.clear(); // the file is gone: fetched again
	pages->addWidget(buildSignedOut());
	pages->addWidget(buildSettings());
	pages->addWidget(buildSignedIn());
	pages->addWidget(buildBroadcastEditor());
	support = new SupportPanel(api, this);
	pages->addWidget(support);
	// The gear is on while Settings (or Support, under it) is.
	connect(pages, &QStackedWidget::currentChanged, this, [this](int page) {
		settingsGear->setChecked(page == SettingsPage || page == SupportPage);
		settingsGear->setToolTip(settingsGear->isChecked() ? tr("Close settings") : tr("Settings"));
	});
	connect(support, &SupportPanel::back, this, [this]() { pages->setCurrentIndex(SettingsPage); });
	connect(support, &SupportPanel::unreadChanged, this, &Dock::showSupportUnread);
	fillLanguageBoxes();
	applyTheme();
	ui::tabFocusOnly(this);

	connect(updater, &Updater::changed, this, &Dock::showUpdate);
	updater->setMayInstall([this]() { return session->state() == Session::State::Idle; });
	connect(login, &ConnectLogin::finished, this,
		[this](const QString &key, const QString &account, const Workspace &workspace, const QString &error) {
			setSigningIn(false);
			if (!key.isEmpty()) {
				signedIn(key, account, workspace, true);
				// Back from the browser: OBS comes to the front.
				window()->raise();
				window()->activateWindow();
			} else {
				signInStatus->setText(error);
				set_level(signInStatus, error.isEmpty() ? "" : "error");
			}
		});
	connect(workspaceLogin, &ConnectLogin::finished, this,
		[this](const QString &key, const QString &account, const Workspace &workspace, const QString &error) {
			changingWorkspace = false;
			if (key.isEmpty()) {
				// Cancelled or failed: the key and workspace in use stay.
				workspaceError = error;
				showWorkspace();
				return;
			}
			window()->raise();
			window()->activateWindow();
			workspaceChosen(key, account, workspace);
		});
	connect(api, &Api::unauthorized, this,
		[this]() { signOut(tr("VocalStack no longer accepts this sign-in. Sign in again.")); });
	connect(session, &Session::stateChanged, this, &Dock::onState);
	connect(session, &Session::status, this, &Dock::onStatus);
	connect(session, &Session::notices, this, &Dock::showNotices);
	connect(session, &Session::spokenLanguageChanged, this, [this](const QString &lang) {
		spokenBox->setCurrentIndex(qMax(0, spokenBox->findData(lang)));
		updateLiveSummary();
		if (lang.isEmpty())
			heard.clear(); // back on Auto: heard afresh
		showHeard();
		applyCcLanguages(); // As spoken follows
	});
	connect(session, &Session::broadcastRefused, this, [this](const QString &was, const QString &error) {
		{
			const QSignalBlocker quiet(broadcastBox);
			broadcastBox->setCurrentIndex(qMax(0, broadcastBox->findData(was)));
		}
		metadataPanel->showBroadcast();
		session->sendMetadata();
		showBroadcastLink();
		updateLinks();
		onStatus(tr("The broadcast could not be changed: %1").arg(error), Session::Level::Warn);
	});
	connect(session, &Session::listeners, this, [this](int n) {
		SceneHub::instance()->setListeners(n);
		liveListeners->setVisible(n >= 0);
		liveListeners->setText(tr("%n listening", nullptr, qMax(0, n)));
		// Beside the link, in the Viewer link row.
		if (n != linkViewers) {
			linkViewers = n;
			showStreamLink();
		}
	});
	connect(session, &Session::caption, this, [this](const QString &speaker, const QString &text) {
		if (!qEnvironmentVariableIsEmpty("VOCALSTACK_DEBUG"))
			obs_log(LOG_INFO, "caption: %s %s", speaker.toUtf8().constData(), text.toUtf8().constData());
		if (overlay && previewCaptionsShown())
			overlay->setCaption(speaker, text);
	});
	// A language refused (the transcription has all the languages it may):
	// as spoken until the next Start, and Translate's chip says so when it
	// was Translate's. My preview's feed asked for the choice; the feeds
	// are shared with closed captions, whose language may be another.
	connect(session, &Session::captionLanguageRefused, this,
		[this]() { applyTranslate(TranslateEvent::Refused, translate.choice); });
	connect(session->captionFeeds(), &CaptionFeeds::refused, this,
		[this](const QString &lang) { applyTranslate(TranslateEvent::Refused, lang); });

	// Whether the scenes show VocalStack Captions: read every second (a
	// source's show/hide also fires for multiview and properties windows,
	// so it can't say what the preview or the stream shows).
	sceneCheck = new QTimer(this);
	sceneCheck->setInterval(1000);
	connect(sceneCheck, &QTimer::timeout, this, &Dock::checkCaptionScenes);
	connect(sceneCheck, &QTimer::timeout, this, &Dock::showMeter);
	sceneCheck->start();
	translate.choice = settings.captionLanguage;
	checkCaptionScenes();

	// Instant start: while the dock is on screen, signed in, idle and in
	// use, VocalStack keeps an engine loaded for the next Start.
	warm = new WarmPing(
		api, this,
		[this]() {
			return !settings.apiKey.isEmpty() && session->state() == Session::State::Idle && isVisible() &&
			       !window()->isMinimized() && !session->isSuspended();
		},
		[this]() { return settings.spokenLanguage; }, this);

	connect(subtitles, &RecordingSubtitles::saved, this, [this](const QStringList &paths) {
		QStringList names;
		for (const QString &p : paths)
			names << QFileInfo(p).fileName();
		showIdleNote(tr("Subtitles saved beside the recording: %1").arg(names.join(QStringLiteral(", "))));
	});
	connect(subtitles, &RecordingSubtitles::failed, this,
		[this](const QString &error) { onStatus(error, Session::Level::Warn); });

	// Suspended: the callout says it, not the status line too; gone once
	// a Start is pressed or another account signs in.
	connect(session, &Session::status, this, [this](const QString &text, Session::Level) {
		if (session->state() == Session::State::Idle && session->isSuspended() &&
		    text == session->suspendedMessage())
			idleStatus->hide();
	});
	connect(session, &Session::stateChanged, this, [this](Session::State s) {
		if (s == Session::State::Starting)
			suspendedCallout->hide();
	});
	connect(sceneCheck, &QTimer::timeout, this, [this]() {
		if (!session->isSuspended() && !suspendedCallout->isHidden())
			suspendedCallout->hide();
	});

	api->setKey(settings.apiKey);
	showSignedIn(!settings.apiKey.isEmpty(), false);
	onState(session->state());
}

void Dock::recordingChanged(Recording r)
{
	switch (r) {
	case Recording::Started:
		subtitles->recordingStarted();
		break;
	case Recording::Stopped:
		subtitles->recordingStopped();
		break;
	case Recording::Paused:
		subtitles->recordingPaused(true);
		break;
	case Recording::Resumed:
		subtitles->recordingPaused(false);
		break;
	}
}

void Dock::showIdleNote(const QString &text)
{
	if (session->state() != Session::State::Idle)
		return;
	idleStatus->setText(text.toHtmlEscaped());
	set_level(idleStatus, "");
	idleStatus->setVisible(!text.isEmpty());
}

// One stylesheet for the dock, from the theme OBS is in; again, with the
// links, when OBS's theme changes between dark and light.
void Dock::applyTheme()
{
	const ui::Theme theme = ui::Theme::of(this);
	darkTheme = theme.dark;
	setStyleSheet(theme.stylesheet());
	ui::polishFields(this);
	joinLabel->setText(tr("No account? %1").arg(anchor(this, "join", tr("Create one free"))));
	if (edLinkNote->text().contains("<a "))
		edLinkNote->clear();
	showWorkspace(); // its Cancel link, in this theme's blue
	showUpdate();
}

void Dock::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::PaletteChange && ui::Theme::of(this).dark != darkTheme)
		applyTheme();
}

// Open transcript ↗ and Copy transcript link side by side where each half
// has room for the longer of the two in full (and for ✓ Link copied, so
// neither jumps), else one over the other.
void Dock::fitTranscript()
{
	if (!transcriptActions)
		return;
	// Its hint is by its longest form, whatever it says now.
	const int chrome = copyLinkButton->sizeHint().width() - ui::wordsWidth(copyLinkButton, tr("Copy transcript link"));
	const int widest = qMax(qMax(openButton->sizeHint().width(), copyLinkButton->sizeHint().width()),
				ui::wordsWidth(copyLinkButton, tr("✓ Link copied")) + chrome);
	const QMargins around = transcriptButtons->contentsMargins();
	const int room = transcriptActions->width() - around.left() - around.right();
	const QBoxLayout::Direction way = room >= 2 * widest + transcriptButtons->spacing() ? QBoxLayout::LeftToRight
											     : QBoxLayout::TopToBottom;
	if (transcriptButtons->direction() != way)
		transcriptButtons->setDirection(way);
}

void Dock::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	if (warm)
		warm->refresh();
	readTrack();
}

void Dock::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	if (warm)
		warm->refresh();
	readTrack();
	setSample(false);
}

QWidget *Dock::pageHeader(QLabel **titleLabel, QLabel **subtitleLabel, QWidget *beside)
{
	auto *w = new QWidget;
	auto *v = new QVBoxLayout(w);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(6);
	auto *back = ui::linkButton(tr("‹  Back"));
	back->setToolTip(tr("Back (Esc)"));
	QFont bf = back->font();
	bf.setWeight(QFont::DemiBold);
	back->setFont(bf);
	connect(back, &QToolButton::clicked, this, &Dock::goBack);
	v->addWidget(back, 0, Qt::AlignLeft);
	*titleLabel = ui::title(QString());
	if (beside) {
		// Beside the title: an (i), say.
		auto *row = new QHBoxLayout;
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(8);
		row->addWidget(*titleLabel);
		row->addWidget(beside, 0, Qt::AlignVCenter);
		row->addStretch(1);
		v->addLayout(row);
	} else {
		v->addWidget(*titleLabel);
	}
	if (subtitleLabel) {
		*subtitleLabel = ui::muted();
		v->addWidget(*subtitleLabel);
	}
	return w;
}

void Dock::goBack()
{
	if (pages->currentIndex() == Editor && editDirty &&
	    QMessageBox::question(this, tr("Discard changes?"), tr("Discard your changes to this broadcast?"),
				  QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Discard)
		return;
	editDirty = false;
	pages->setCurrentIndex(Main);
}

// ---------------------------------------------------------------- signed out

QWidget *Dock::buildSignedOut()
{
	auto *content = new QWidget;
	auto *v = new QVBoxLayout(content);
	v->setContentsMargins(0, 0, 4, 0);
	v->setSpacing(0);

	v->addWidget(ui::title(tr("Live captions for your stream")));
	v->addSpacing(GAP_LABEL);
	v->addWidget(ui::muted(tr("Your viewers get live captions and translations three ways: on your video, behind "
				  "the CC button of their player, or at a link they open in their own language.")));
	v->addSpacing(GAP_SECTION);

	// Sign in or create an account here, as the iPhone app does; the
	// browser (VocalStack Connect) stays for company SSO and Google.
	if (settings.deviceId.isEmpty()) {
		settings.deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		settings.save();
	}
	authPanel = new AuthPanel(api, settings.deviceId);
	connect(authPanel, &AuthPanel::signedIn, this,
		[this](const QString &key, const QString &account, const Workspace &workspace) {
			signInStatus->clear();
			signedIn(key, account, workspace, true);
		});
	// One click to the browser, signed in with that account, then the
	// Connect consent screen as with Continue in your browser.
	socialButtons = new SocialButtons(api, content);
	connect(socialButtons, &SocialButtons::chosen, this, [this](const QString &id) {
		setSigningIn(true, id);
		login->start(settings.workspace.id, id);
	});
	if (NATIVE_SIGN_IN) {
		v->addWidget(authPanel);
		v->addSpacing(GAP_SECTION);
		v->addWidget(socialButtons);
		connect(authPanel, &AuthPanel::formsShown, socialButtons, &SocialButtons::setWanted);
		auto *orRow = new QHBoxLayout;
		orRow->setSpacing(8);
		orRow->addWidget(ui::rule(), 1, Qt::AlignVCenter);
		orRow->addWidget(ui::muted(tr("or")));
		orRow->addWidget(ui::rule(), 1, Qt::AlignVCenter);
		v->addLayout(orRow);
		v->addSpacing(GAP_SECTION);
	} else {
		authPanel->hide();
		socialButtons->setWanted(false);
	}

	// In a dock too narrow for its words, fewer of them.
	signInButton = new ui::FitButton(NATIVE_SIGN_IN ? QStringList{tr("Continue in your browser"), tr("In your browser")}
							: QStringList{tr("Sign in with VocalStack"), tr("Sign in")});
	signInButton->setProperty("role", NATIVE_SIGN_IN ? "secondary" : "primary");
	if (NATIVE_SIGN_IN)
		signInButton->setToolTip(tr("For Google, company sign-in (SSO), or to approve OBS from the dashboard"));
	connect(signInButton, &QPushButton::clicked, this, [this]() {
		setSigningIn(true);
		login->start(settings.workspace.id);
	});
	v->addWidget(signInButton);
	v->addSpacing(8);

	auto *waiting = new QHBoxLayout;
	signInStatus = new QLabel;
	signInStatus->setWordWrap(true);
	cancelSignIn = ui::linkButton(tr("Cancel"));
	cancelSignIn->hide();
	connect(cancelSignIn, &QToolButton::clicked, this, [this]() {
		login->cancel();
		setSigningIn(false);
		signInStatus->clear();
	});
	waiting->addWidget(signInStatus, 1);
	waiting->addWidget(cancelSignIn, 0, Qt::AlignTop);
	v->addLayout(waiting);
	signInSpin = new QTimer(this);
	signInSpin->setInterval(90);
	connect(signInSpin, &QTimer::timeout, this, [this]() {
		signInFrame++;
		signInStatus->setText(
			QStringLiteral("%1  %2").arg(ui::SPINNER.at(signInFrame % ui::SPINNER.size()), signInWaiting));
	});
	v->addSpacing(GAP_FIELD);

	// The API key, for those who have one, behind a link.
	keyToggle = ui::linkButton(tr("Use an API key instead ▸"));
	keyToggle->setAccessibleName(tr("Use an API key instead"));
	keyToggle->setMinimumWidth(1); // fitKeyToggle says it in fewer words, rather than cut them
	connect(keyToggle, &QToolButton::clicked, this, [this]() {
		const bool show = !keyRow->isVisible();
		keyRow->setVisible(show);
		fitKeyToggle();
		if (show)
			keyEdit->setFocus();
	});
	v->addWidget(keyToggle, 0, Qt::AlignLeft);
	signedOutContent = content;
	content->installEventFilter(this);
	keyRow = new QWidget;
	auto *kv = new QVBoxLayout(keyRow);
	kv->setContentsMargins(0, GAP_LABEL, 0, 0);
	kv->setSpacing(GAP_LABEL);
	auto *kh = new QHBoxLayout;
	keyEdit = new QLineEdit;
	keyEdit->setEchoMode(QLineEdit::Password);
	keyEdit->setPlaceholderText("vs_key_…");
	auto *useButton = new QPushButton(tr("Use key"));
	useButton->setProperty("role", "secondary");
	connect(useButton, &QPushButton::clicked, this, &Dock::useKey);
	connect(keyEdit, &QLineEdit::returnPressed, this, &Dock::useKey);
	kh->addWidget(keyEdit, 1);
	kh->addWidget(useButton);
	kv->addLayout(kh);
	kv->addWidget(ui::muted(tr("From Developers → API keys in the dashboard.")));
	keyRow->hide();
	v->addWidget(keyRow);
	v->addSpacing(GAP_SECTION);

	joinLabel = ui::muted();
	joinLabel->setTextFormat(Qt::RichText);
	connect(joinLabel, &QLabel::linkActivated, this, [this]() { QDesktopServices::openUrl(QUrl(api->appBase())); });
	// Create account is in the form above, when it shows.
	joinLabel->setVisible(!NATIVE_SIGN_IN);
	v->addWidget(joinLabel);
	v->addStretch(1);
	return scrolling(content);
}

// Use an API key instead, with its arrow (down while the key's field
// shows), in full where the page is wide enough for it; in a narrower dock,
// Use an API key.
void Dock::fitKeyToggle()
{
	if (!keyToggle || !signedOutContent || !keyRow)
		return;
	const QString arrow = keyRow->isHidden() ? QStringLiteral(" ▸") : QStringLiteral(" ▾");
	const int chrome = ui::chromeWidth(keyToggle);
	const QMargins around = signedOutContent->layout()->contentsMargins();
	const int room = signedOutContent->width() - around.left() - around.right();
	const QString whole = tr("Use an API key instead") + arrow;
	const QString words = ui::wordsWidth(keyToggle, whole) + chrome <= room ? whole : tr("Use an API key") + arrow;
	if (keyToggle->text() != words)
		keyToggle->setText(words);
}

void Dock::setSigningIn(bool waiting, const QString &provider)
{
	signInButton->setEnabled(!waiting);
	socialButtons->setWaiting(waiting, provider);
	cancelSignIn->setVisible(waiting);
	set_level(signInStatus, "");
	if (waiting) {
		signInFrame = 0;
		signInWaiting = provider.isEmpty()
					? tr("Continue in your browser…")
					: tr("Continue with %1 in your browser…").arg(social_provider_name(provider));
		signInStatus->setText(QStringLiteral("%1  %2").arg(ui::SPINNER.at(0), signInWaiting));
		signInSpin->start();
	} else {
		signInSpin->stop();
	}
}

// ---------------------------------------------------------------- main page

QWidget *Dock::buildSignedIn()
{
	auto *page = new QWidget;
	auto *pv = new QVBoxLayout(page);
	pv->setContentsMargins(0, 0, 0, 0);
	pv->setSpacing(0);

	auto *content = new QWidget;
	auto *v = new QVBoxLayout(content);
	v->setContentsMargins(0, 0, 4, 0);
	v->setSpacing(0);

	// BROADCAST: a panel like INPUT and OUTPUT, holding the list, edit,
	// the link viewers open, the script and the stream's metadata.
	QVBoxLayout *bpv = nullptr;
	QFrame *broadcastPanel = section_panel(tr("Broadcast"), bpv);
	v->addWidget(broadcastPanel);
	{
		// BROADCAST (i): a broadcast's link stays the same every stream.
		auto *info = new ui::InfoButton(tr("How broadcasts work"));
		connect(info, &QAbstractButton::clicked, this, [this] {
			ui::showBroadcastGuide(this, static_cast<QWidget *>(obs_frontend_get_main_window()));
		});
		heading_info(bpv, info);
	}
	auto *bv = new QVBoxLayout;
	bv->setContentsMargins(0, PANEL_PAD, 0, 0);
	bv->setSpacing(GAP_LABEL);
	auto *row = new QHBoxLayout;
	row->setSpacing(6);
	broadcastBox = new ui::ReloadingCombo;
	broadcastBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	broadcastBox->setMinimumContentsLength(8);
	// As wide as the row leaves it, in a narrow dock too: it elides its own
	// words.
	broadcastBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	broadcastBox->addItem(tr("Loading…"), QString::fromLatin1(LOADING));
	connect(broadcastBox, &ui::ReloadingCombo::aboutToShowPopup, this, [this]() {
		if (QDateTime::currentMSecsSinceEpoch() - broadcastsLoadedAt > BROADCASTS_FRESH_MS)
			loadBroadcasts();
	});
	connect(broadcastBox, &QComboBox::activated, this, [this](int index) {
		const QString id = broadcastBox->itemData(index).toString();
		if (id == QLatin1String(LOADING))
			return;
		if (id == QLatin1String(NEW_BROADCAST)) {
			broadcastBox->setCurrentIndex(qMax(0, broadcastBox->findData(settings.broadcastId)));
			openBroadcastEditor(QString());
			return;
		}
		chooseBroadcast(id);
	});
	editBroadcastButton = new QPushButton;
	editBroadcastButton->setCursor(Qt::PointingHandCursor);
	editBroadcastButton->setProperty("role", "edit");
	connect(editBroadcastButton, &QPushButton::clicked, this, [this]() {
		openBroadcastEditor(broadcastObjects.contains(settings.broadcastId) ? settings.broadcastId : QString());
	});
	row->addWidget(broadcastBox, 1);
	row->addWidget(editBroadcastButton);
	bv->addLayout(row);
	auto *linkRow = new QHBoxLayout;
	linkRow->setSpacing(4);
	broadcastLink = new ui::ElidedLabel;
	broadcastLink->setProperty("role", "muted");
	copyBroadcastButton = ui::linkButton(tr("Copy"));
	copyBroadcastButton->setToolTip(tr("Copy the broadcast's link, for viewers"));
	connect(copyBroadcastButton, &QToolButton::clicked, this, &Dock::copyBroadcastLink);
	// Retry a failed load, or make the first broadcast.
	broadcastAction = ui::linkButton(QString());
	broadcastAction->hide();
	connect(broadcastAction, &QToolButton::clicked, this, [this]() {
		if (broadcastsFailed)
			loadBroadcasts();
		else
			openBroadcastEditor(QString());
	});
	linkRow->addWidget(broadcastLink);
	linkRow->addWidget(copyBroadcastButton);
	linkRow->addWidget(broadcastAction);
	linkRow->addStretch(1);
	bv->addLayout(linkRow);
	// While live, in place of the fields that cannot change.
	liveSummary = ui::muted();
	liveSummary->setWordWrap(true);
	liveSummary->hide();
	bv->addWidget(liveSummary);
	bpv->addLayout(bv);

	// The broadcast's scripts, when it has any to follow.
	scriptBlock = new QWidget;
	auto *sv = new QVBoxLayout(scriptBlock);
	sv->setContentsMargins(0, PANEL_FIELD_GAP, 0, 0);
	sv->setSpacing(GAP_LABEL);
	auto *scriptHead = new QHBoxLayout;
	scriptHead->addWidget(ui::eyebrow(tr("Script")));
	scriptHead->addStretch(1);
	scriptCount = ui::eyebrow(QString());
	scriptHead->addWidget(scriptCount);
	sv->addLayout(scriptHead);
	auto *rowsHost = new QWidget;
	scriptRows = new QVBoxLayout(rowsHost);
	scriptRows->setContentsMargins(0, 0, 0, 0);
	scriptRows->setSpacing(6);
	scriptScroll = new QScrollArea;
	scriptScroll->setProperty("role", "page");
	scriptScroll->setFrameShape(QFrame::NoFrame);
	scriptScroll->setWidgetResizable(true);
	scriptScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scriptScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	scriptScroll->setWidget(rowsHost);
	connect(scriptScroll->verticalScrollBar(), &QScrollBar::valueChanged, this, &Dock::updateScriptHint);
	connect(scriptScroll->verticalScrollBar(), &QScrollBar::rangeChanged, this, &Dock::updateScriptHint);
	sv->addWidget(scriptScroll);
	scriptHint = ui::muted();
	scriptHint->setAlignment(Qt::AlignCenter);
	scriptHint->hide();
	sv->addWidget(scriptHint);
	// "No script" stays in reach below the list, however long it is.
	scriptFoot = new QVBoxLayout;
	scriptFoot->setContentsMargins(0, 2, 0, 0);
	sv->addLayout(scriptFoot);
	scriptBlock->hide();
	bpv->addWidget(scriptBlock);

	// METADATA: kept for each broadcast, sent with each stream; changes
	// while live go to the stream at once.
	metadataPanel = new MetadataPanel(api, &settings);
	metadataPanel->setContentsMargins(0, PANEL_FIELD_GAP, 0, 0);
	bpv->addWidget(metadataPanel);
	connect(metadataPanel, &MetadataPanel::edited, session, &Session::sendMetadata);
	connect(session, &Session::metadataRefusedLive, this, [this](const QString &error) {
		onStatus(tr("The metadata change was not saved: %1").arg(error), Session::Level::Warn);
	});

	// One chip, as wide as the field: Auto detect or the language, in
	// words. Its picker has Auto detect above every language.
	spokenBox = new ui::LanguageChip;
	spokenBox->addItem(tr("Auto detect"), QString());
	spokenBox->setAccessibleName(tr("Spoken language"));
	spokenBox->setToolTip(tr("The language you speak. Auto detect follows speakers who switch languages; naming "
				 "one helps with noisy audio and heavy accents. For captions in another language, "
				 "use Translate."));
	spokenBox->setOpener([this]() { openSpokenPicker(); });
	spokenBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	// Whichever way the language changes (a broadcast's default, the
	// server's, the list arriving with its names), the chip says it.
	connect(spokenBox, &QComboBox::currentIndexChanged, this, &Dock::showSpoken);
	showSpoken();
	// INPUT: Spoken language, Send and Audio track, in a panel of their
	// own; hidden while live (the panel's gap above it with it).
	inputBlock = new QWidget;
	auto *inputOuter = new QVBoxLayout(inputBlock);
	inputOuter->setContentsMargins(0, MAIN_SECTION_GAP, 0, 0);
	QVBoxLayout *iv = nullptr;
	inputOuter->addWidget(section_panel(tr("Input"), iv));
	v->addWidget(inputBlock);
	spokenBlock = ui::field(iv, tr("Spoken language"), spokenBox);
	spokenBlock->layout()->setContentsMargins(0, PANEL_PAD, 0, 0);
	{
		// Its name, and on its right, while live on Auto detect, the
		// language heard: in the name's own small type, so the line is
		// the same height with it or without.
		auto *block = static_cast<QVBoxLayout *>(spokenBlock->layout());
		QWidget *name = block->itemAt(0)->widget();
		block->removeWidget(name);
		auto *head = new QHBoxLayout;
		head->setContentsMargins(0, 0, 0, 0);
		head->setSpacing(8);
		head->addWidget(name);
		heardLabel = new ui::ElidedLabel;
		heardLabel->setElideMode(Qt::ElideRight);
		heardLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		heardLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		QFont hf = name->font();
		hf.setCapitalization(QFont::MixedCase);
		hf.setLetterSpacing(QFont::AbsoluteSpacing, 0);
		heardLabel->setFont(hf);
		heardLabel->setProperty("role", "eyebrow"); // its grey, not its capitals
		heardLabel->setCursor(Qt::WhatsThisCursor);
		heardLabel->setFixedHeight(name->sizeHint().height());
		head->addWidget(heardLabel, 1);
		block->insertLayout(0, head);
		// A change of language flashes it: brand blue, back to grey.
		heardFlash = new QVariantAnimation(this);
		heardFlash->setDuration(1600);
		heardFlash->setEasingCurve(QEasingCurve::InQuad);
		connect(heardFlash, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
			heardLabel->setStyleSheet(QStringLiteral("color: %1;").arg(v.value<QColor>().name(QColor::HexArgb)));
		});
		connect(heardFlash, &QVariantAnimation::finished, this, [this]() { heardLabel->setStyleSheet(QString()); });
		connect(session, &Session::heardLanguage, this, [this](const QString &code) {
			const bool changed = heard.add(code);
			showHeard(); // the tooltip's counts too
			// On Auto detect, closed captions as spoken may be hearing a
			// language they can't show: their note says so. What is sent
			// stays as chosen, and nothing is saved for a line heard.
			if (changed)
				showCcNote();
			if (changed && !heardLabel->fullText().isEmpty()) {
				const QColor grey = heardLabel->palette().color(QPalette::WindowText);
				heardFlash->stop();
				heardFlash->setStartValue(QColor(0x55, 0xab, 0xe5));
				heardFlash->setKeyValueAt(0.35, QColor(0x55, 0xab, 0xe5));
				heardFlash->setEndValue(grey);
				heardFlash->start();
			}
		});
	}

	sendSwitch = new ui::Segmented;
	sendSwitch->addOption(tr("Audio only"), false);
	sendSwitch->addOption(tr("Audio + video"), true, tr("Also keeps your video with the transcript in VocalStack"));
	sendSwitch->setValue(settings.sendVideo);
	connect(sendSwitch, &ui::Segmented::changed, this, [this](const QVariant &value) {
		settings.sendVideo = value.toBool();
		settings.save();
		updateLiveSummary();
	});
	sendBlock = ui::field(iv, tr("Send"), sendSwitch);
	sendBlock->layout()->setContentsMargins(0, PANEL_FIELD_GAP, 0, 0);

	// AUDIO: which of OBS's audio tracks (a microphone-only one keeps game
	// audio and music out of the transcript), its level, what is on it.
	// Words only when something is wrong. Names as OBS's settings have
	// them, read again each time the list opens.
	audioTrackBox = new ui::ReloadingCombo;
	audioTrackBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	fillAudioTracks();
	connect(audioTrackBox, &ui::ReloadingCombo::aboutToShowPopup, this, &Dock::fillAudioTracks);
	connect(audioTrackBox, &QComboBox::activated, this, [this](int index) {
		settings.audioTrack = audioTrackBox->itemData(index).toInt();
		readTrack();
		settings.save();
		updateLiveSummary();
	});
	audioTrackBox->setToolTip(tr("The OBS audio track sent to VocalStack"));
	trackReader = new TrackReader(this);
	auto *audioWidget = new QWidget;
	auto *av = new QVBoxLayout(audioWidget);
	av->setContentsMargins(0, PANEL_FIELD_GAP, 0, 0);
	av->setSpacing(GAP_LABEL);
	av->addWidget(ui::eyebrow(tr("Audio")));
	// The meter and what it hears first; the track itself behind Change
	// (most people have everything on Track 1 and never change it).
	meterBar = new TrackMeterBar(trackReader);
	av->addWidget(meterBar);
	auto *lineRow = new QHBoxLayout;
	lineRow->setSpacing(6);
	auto *line = new ui::ElidedLabel;
	line->setElideMode(Qt::ElideRight);
	line->setProperty("role", "muted");
	meterLine = line;
	lineRow->addWidget(meterLine, 1);
	changeTrackButton = ui::linkButton(tr("Change"));
	changeTrackButton->setToolTip(tr("Choose the OBS audio track sent to VocalStack"));
	connect(changeTrackButton, &QToolButton::clicked, this, [this]() { setTrackOpen(!trackOpen); });
	lineRow->addWidget(changeTrackButton, 0, Qt::AlignTop);
	av->addLayout(lineRow);
	trackRowWidget = new QWidget;
	auto *trackRow = new QHBoxLayout(trackRowWidget);
	trackRow->setContentsMargins(0, 0, 0, 0);
	trackRow->setSpacing(6);
	trackRow->addWidget(audioTrackBox, 1);
	// ⋮ as on every row of OBS's Audio Mixer: Advanced Audio Properties,
	// where a source is put on a track. Shown where OBS has that action.
	advMenuButton = ui::linkButton(QStringLiteral("⋮"));
	advMenuButton->setToolTip(tr("Advanced Audio Properties"));
	advMenuButton->setAccessibleName(tr("Advanced Audio Properties"));
	advMenuButton->hide();
	connect(advMenuButton, &QToolButton::clicked, this, [this]() {
		if (advAudioAction)
			advAudioAction->trigger();
	});
	trackRow->addWidget(advMenuButton);
	av->addWidget(trackRowWidget);
	trackRowWidget->hide();
	connect(trackReader, &TrackReader::flatChanged, this, &Dock::showMeter);
	iv->addWidget(audioWidget);
	audioBlock = audioWidget;

	// Closed captions' and the viewer link's Translate (showCcChoice and
	// showStreamLink say what each reads): the language closed captions
	// carry in OBS's own stream, and the languages on the viewer link, as
	// many as wanted. Each opens its picker; both can change while live.
	streamLangBox = new ui::LanguageChip;
	streamLangBox->setToolTip(tr("Sent in your stream as 608 closed captions. Viewers choose size and colours in "
				     "their player."));
	streamLangBox->setOpener([this]() { openCcPicker(); });
	linkBox = new ui::LanguageChip;
	linkBox->setToolTip(tr("A page viewers open from a link or QR code, on any phone or browser. No app."));
	linkBox->setOpener([this]() { openLinkPicker(); });
	connect(streamCaptions, &StreamCaptions::droppingChanged, this, &Dock::showCcNote);

	// OUTPUT: the places captions go, one row each, in a panel of its own.
	// Idle and live. Every row is built the same way: its name, a switch at
	// the right end of the name's line, and under them, while it is on,
	// what it is set to: first its Translate (the 文A mark, Translate, and
	// Off or the language; it opens the row's language picker). Off, a row
	// is its name's line alone.
	QVBoxLayout *outputBody = nullptr;
	QFrame *outputPanel = section_panel(tr("Output"), outputBody);
	{
		// OUTPUT (i): a guide to where each kind of caption shows, and who
		// sees it.
		auto *info = new ui::InfoButton(tr("How captions work"));
		connect(info, &QAbstractButton::clicked, this, [this] {
			ui::showCaptionsGuide(this, static_cast<QWidget *>(obs_frontend_get_main_window()));
		});
		heading_info(outputBody, info);
	}
	auto *capBlock = new QWidget;
	outputBody->addWidget(capBlock);
	auto *cv = new QVBoxLayout(capBlock);
	cv->setContentsMargins(0, PANEL_PAD, 0, 0);
	cv->setSpacing(0);
	// A row's name and its switch, named as the row. The switch stays at
	// the right end of the name's first line at every width (the name wraps
	// beside it in a dock too narrow for both), so the rows' switches line
	// up.
	auto rowLine = [](const QString &name, ui::Switch *onOff) {
		auto *line = new ui::NameLine(name);
		line->setEndStays(true);
		onOff->setAccessibleName(name);
		line->add(onOff);
		return line;
	};
	// What a row is set to, under its name while it is on: in a box that
	// carries its own gap, so nothing stays behind while it is hidden.
	auto rowOptions = [](QWidget *&box) {
		box = new QWidget;
		auto *options = new QVBoxLayout(box);
		options->setContentsMargins(0, 2, 0, 0);
		options->setSpacing(2);
		box->hide();
		return options;
	};
	// On video: the VocalStack Captions source showing in the program
	// scene. Its switch puts it there (the source added, or a hidden one
	// shown) and hides it again, and follows the scene (showOnVideo). On,
	// under it: Translate, the language every VocalStack Captions source
	// shows and My preview too, and at the right end of that line Style
	// and Sample. Open captions, the name people search for, is said once,
	// on hover.
	onVideoSwitch = new ui::Switch;
	connect(onVideoSwitch, &ui::Switch::toggled, this, &Dock::setOnVideo);
	{
		ui::NameLine *line = rowLine(tr("On video"), onVideoSwitch);
		line->name()->setToolTip(tr("Captions drawn into your picture. Everyone sees them (open captions)."));
		cv->addWidget(line);
	}
	translateBox = new ui::LanguageChip;
	translateBox->setToolTip(translate_tip());
	translateBox->addItem(tr("As spoken"), QString());
	translateBox->setOpener([this]() { openTranslatePicker(); });
	sampleButton = ui::linkButton(tr("Sample"));
	sampleButton->setCheckable(true);
	connect(sampleButton, &QToolButton::clicked, this, [this]() { setSample(!sampleOn); });
	// Style: the way to the look of the captions on the video, which is
	// set in OBS's own Properties window for the source.
	styleButton = ui::linkButton(tr("Style"));
	styleButton->setToolTip(tr("Font, colours, width and lines of the captions on your video"));
	connect(styleButton, &QToolButton::clicked, this, []() { open_captions_properties(); });
	onVideoOptions = new ui::OptionsLine(translateBox);
	for (QToolButton *link : {styleButton, sampleButton}) {
		link->setMinimumWidth(1); // drawn whole in a little less than it asks, in a narrow dock
		onVideoOptions->add(link);
	}
	onVideoOptions->installEventFilter(this);
	rowOptions(onVideoBox)->addWidget(onVideoOptions);
	cv->addWidget(onVideoBox);
	sampleTimer = new QTimer(this);
	sampleTimer->setSingleShot(true);
	sampleTimer->setInterval(60000);
	connect(sampleTimer, &QTimer::timeout, this, [this]() { setSample(false); });
	// Closed captions: CEA-608 in OBS's own stream. On, under it:
	// Translate, the one language they carry, and a line only for what
	// needs doing (showCcNote).
	ccSwitch = new ui::Switch;
	connect(ccSwitch, &ui::Switch::toggled, this, &Dock::setClosedCaptions);
	{
		ui::NameLine *line = rowLine(tr("Closed captions"), ccSwitch);
		ccName = line->name();
		cv->addSpacing(8);
		cv->addWidget(line);
	}
	ccNote = ui::muted();
	ccNote->setTextFormat(Qt::RichText);
	ccNote->hide();
	// "Show them all with a viewer link": this stream's link, made at Start.
	connect(ccNote, &QLabel::linkActivated, this, &Dock::createStreamLink);
	{
		QVBoxLayout *options = rowOptions(ccBox);
		options->addWidget(new ui::OptionsLine(streamLangBox));
		options->addWidget(ccNote);
		cv->addWidget(ccBox);
	}
	// Viewer link: a page viewers open from a link or QR code. Which link
	// it is follows the BROADCAST panel alone: the chosen broadcast's, or
	// with none this stream's own. On, under it: Translate, its languages;
	// then the link itself once there is one (ui::StreamLinkOffer). What a
	// viewer link is, on hover (and in the guide).
	linkSwitch = new ui::Switch;
	connect(linkSwitch, &ui::Switch::toggled, this, &Dock::setViewerLink);
	{
		ui::NameLine *line = rowLine(tr("Viewer link"), linkSwitch);
		line->name()->setToolTip(linkBox->toolTip());
		cv->addSpacing(8);
		cv->addWidget(line);
	}
	linkOffer = new ui::StreamLinkOffer;
	{
		QVBoxLayout *options = rowOptions(linkRowBox);
		options->addWidget(new ui::OptionsLine(linkBox));
		options->addWidget(linkOffer);
		cv->addWidget(linkRowBox);
	}
	connect(linkOffer, &ui::StreamLinkOffer::retry, this, [this]() { makeStreamLink(settings.transcriptionId); });
	// The link's QR code, as the VocalStack Broadcast Link source in this scene.
	connect(linkOffer, &ui::StreamLinkOffer::addQr, this, [this]() {
		if (!add_link_to_scene())
			linkOffer->sayNoScene();
		checkCaptionScenes();
	});
	connect(session, &Session::live, this, [this](const QString &id) {
		if (id != linkFor) {
			linkUrl.clear();
			linkError.clear();
		}
		if (settings.playerLink && linkWanted(captionPlan()) && broadcastUrl().isEmpty())
			makeStreamLink(id);
		else
			showStreamLink();
		// Started by hand, and running (not when Start was asked for: it
		// may be refused, or fail): from now on captions may start with
		// OBS, and a new install's first captions go on the video.
		if (startByHand)
			markStartedByHand();
		placeCaptionsAtFirstStart();
	});
	// My preview: the overlay on OBS's preview, for the streamer alone
	// (said on hover). In a box of its own (its gap inside it), so it can
	// go while the scene shows captions and it cannot be used. On, with On
	// video off, under it: Translate, the same choice On video's chip is
	// (which is not there to see or change then).
	captionsToggle = new ui::Switch;
	captionsToggle->setChecked(settings.showCaptions);
	connect(captionsToggle, &ui::Switch::toggled, this, [this](bool on) {
		settings.showCaptions = on;
		settings.save();
		if (!on && overlay)
			overlay->setCaption(QString(), QString());
		showPreviewToggle();
	});
	previewRow = new QWidget;
	{
		auto *prv = new QVBoxLayout(previewRow);
		prv->setContentsMargins(0, 8, 0, 0);
		prv->setSpacing(0);
		ui::NameLine *line = rowLine(tr("My preview"), captionsToggle);
		line->name()->setToolTip(tr("Only you see it"));
		prv->addWidget(line);
		previewTranslateBox = new ui::LanguageChip;
		previewTranslateBox->setToolTip(translate_tip());
		previewTranslateBox->addItem(tr("As spoken"), QString());
		previewTranslateBox->setOpener([this]() { openTranslatePicker(); });
		QVBoxLayout *options = rowOptions(previewOptions);
		options->addWidget(new ui::OptionsLine(previewTranslateBox));
		prv->addWidget(previewOptions);
	}
	cv->addWidget(previewRow);
	// A row inside More options: its name with its controls at the right
	// end of its line (under the name in a dock too narrow for both:
	// ui::NameLine), and a line under it. Returns the name's line.
	auto captionRow = [](const QString &name, const QList<QWidget *> &controls, QVBoxLayout *into) {
		if (into->count() > 0)
			into->addSpacing(8);
		auto *line = new ui::NameLine(name);
		for (QWidget *c : controls)
			line->add(c);
		into->addWidget(line);
		return line;
	};
	// More options: rarer choices, folded away until asked for. A row of its
	// own, its name where the rows' names start and its
	// chevron where their controls end; folded, it says what is inside.
	cv->addSpacing(8);
	moreCaptionsButton = new ui::Disclosure(tr("More options"));
	cv->addWidget(moreCaptionsButton);
	moreCaptions = new QWidget;
	auto *outer = new QVBoxLayout(moreCaptions);
	outer->setContentsMargins(0, 8, 0, 0); // 8 px apart, as the rows are
	// Its own panel, a shade off the page, so it reads as one group.
	auto *panel = new QWidget;
	panel->setProperty("role", "subpanel");
	panel->setAttribute(Qt::WA_StyledBackground);
	outer->addWidget(panel);
	auto *mv = new QVBoxLayout(panel);
	mv->setContentsMargins(MORE_PAD, 4, MORE_PAD, 12);
	mv->setSpacing(0);
	moreBody = mv;
	cv->addWidget(moreCaptions);
	moreCaptions->hide();
	connect(moreCaptionsButton, &QAbstractButton::toggled, this, [this](bool open) {
		fitMoreCaptions();
		moreCaptions->setVisible(open);
	});
	// Detect speakers: who is speaking told apart, so captions and the
	// transcript can name them. Its three choices too wide for a row's
	// right: under its name, as the fields above are.
	{
		auto *label = new QLabel(tr("Detect speakers"));
		QFont f = label->font();
		f.setWeight(QFont::DemiBold);
		label->setFont(f);
		label->setWordWrap(true); // in a dock too narrow for it on one line
		label->setToolTip(tr("Follows the broadcast's default until you change it here."));
		mv->addWidget(label);
	}
	mv->addSpacing(GAP_LABEL);
	speakersSwitch = speakers_switch();
	speakersSwitch->setAccessibleName(tr("Detect speakers"));
	set_speakers(speakersSwitch, settings.speakerLabels);
	CaptionTrack::setLabelMode(settings.speakerLabels);
	connect(speakersSwitch, &ui::Segmented::changed, this, [this](const QVariant &value) {
		settings.speakerLabels = value.toString();
		settings.save();
		CaptionTrack::setLabelMode(settings.speakerLabels);
		session->refreshSpeakerLabels();
		session->sendSpeakerLabels(); // while live
		showMoreCaptions();
		if (sampleOn)
			setSample(true); // the sample's label follows
	});
	mv->addWidget(speakersSwitch);
	// My preview's background: the box behind the captions over the preview.
	captionColorReset = ui::linkButton(tr("Reset"), nullptr, "muted");
	connect(captionColorReset, &QToolButton::clicked, this, [this]() {
		settings.captionBackground.clear();
		settings.save();
		showCaptionColor();
	});
	captionColorButton = new QToolButton;
	captionColorButton->setFixedSize(48, 28); // as the switches
	captionColorButton->setCursor(Qt::PointingHandCursor);
	captionColorButton->setAccessibleName(tr("Preview background"));
	connect(captionColorButton, &QToolButton::clicked, this, [this]() {
		const QColor was = settings.captionBackground.isEmpty() ? QColor(10, 12, 41, 190)
								       : QColor(settings.captionBackground);
		const QColor c = QColorDialog::getColor(was, this, tr("Caption background"), QColorDialog::ShowAlphaChannel);
		if (!c.isValid())
			return;
		settings.captionBackground = c.name(QColor::HexArgb);
		settings.save();
		showCaptionColor();
	});
	// A row as the ones above are, 16 px under Detect speakers. What it is,
	// on hover.
	mv->addSpacing(GAP_FIELD - 8);
	{
		ui::NameLine *line = captionRow(tr("Preview background"), {captionColorReset, captionColorButton}, mv);
		line->setLowerAlignment(Qt::AlignRight);
		line->name()->setToolTip(
			tr("The box behind the captions over your preview. Lower its opacity to see more of the scene."));
	}
	showCaptionColor();
	v->addSpacing(MAIN_SECTION_GAP);
	v->addWidget(outputPanel);
	setSample(false);

	// Start, or where it is and Stop, and over it the "Start with stream or
	// recording" switch: pinned at the bottom of the dock, under the page
	// that scrolls (added after it, below). The mode is settings.followObs,
	// set here only; in force, and its switch there, once captions were
	// started by hand on this install (updateFollowHint).
	startPanel = new StartPanel;
	startPanel->setFollowOffered(settings.startedByHand);
	startPanel->setFollow(startview::follows(settings.followObs, settings.startedByHand));
	connect(startPanel, &StartPanel::startClicked, this, &Dock::toggle);
	connect(startPanel, &StartPanel::stopClicked, this, &Dock::toggle);
	connect(startPanel, &StartPanel::followChanged, this, [this](bool on) {
		settings.followObs = on;
		settings.save();
		updateFollowHint();
	});
	// In the page: the live card and VocalStack's notices.
	auto *under = new QVBoxLayout;
	under->setContentsMargins(0, GAP_SECTION, 0, 0);
	under->setSpacing(8);
	idleStatus = new QLabel;
	idleStatus->setWordWrap(true);
	idleStatus->setTextFormat(Qt::RichText);
	connect(idleStatus, &QLabel::linkActivated, this, [this](const QString &link) {
		if (link == "update") {
			updateWanted = true;
			showUpdate();
		} else if (link == "upgrade" || link == "support") {
			followCutLink(link);
		} else {
			QDesktopServices::openUrl(QUrl(link));
		}
	});
	idleStatus->hide();
	// Why the last transcription stopped at the cut: its own callout above
	// the status line, so a later note (subtitles saved) never replaces it.
	endCallout = new ui::Callout;
	endCallout->setTone("warn");
	endCallout->setDismissible(true);
	endButton = new ui::FitButton({});
	endButton->setProperty("role", "secondary");
	connect(endButton, &QPushButton::clicked, this, [this]() { followCutLink(settings.cutButton); });
	endCallout->addAction(endButton);
	connect(endCallout, &ui::Callout::dismissed, this, &Dock::clearEndNotice);
	endCallout->hide();
	startPanel->addNote(endCallout);
	connect(session, &Session::cut, this, &Dock::onCut);
	// The workspace's credit: what it covers before Start, that captions
	// are about to stop for it, and why VocalStack stopped them (showCredit).
	creditCallout = new ui::Callout;
	{
		auto *rows = new ButtonRows;
		auto button = [this, rows](const QString &text, CreditText::Button which) {
			auto *b = new QPushButton(text);
			b->setProperty("role", "secondary");
			connect(b, &QPushButton::clicked, this, [this, which]() { followCreditButton(which); });
			rows->add(b);
			return b;
		};
		creditAdd = button(tr("Add credit"), CreditText::AddCredit);
		creditPremium = button(tr("Get Premium"), CreditText::GetPremium);
		creditTalk = button(tr("Talk to us"), CreditText::TalkToUs);
		creditBilling = button(tr("Open billing"), CreditText::OpenBilling);
		creditKeys = button(tr("Open API keys"), CreditText::ApiKeys);
		creditButtons = rows;
		creditCallout->addAction(rows);
	}
	connect(creditCallout, &ui::Callout::dismissed, this, [this]() {
		// Why the captions stopped or did not start is over; what would be
		// said in its place stays unsaid too, until the rule says another.
		credit.clearNotice();
		creditDismissed = session->state() == Session::State::Idle
					  ? credit.idle(settings.maxDurationS, CreditWorkspace()).kind
					  : creditShown.kind;
		showCredit();
	});
	creditCallout->hide();
	startPanel->addNote(creditCallout);
	creditPoll = new QTimer(this);
	connect(creditPoll, &QTimer::timeout, this, [this]() {
		refreshPlan();
		scheduleCredit();
	});
	connect(session, &Session::creditStop, this, [this](const QString &reason) {
		credit.stopped(reason, QDateTime::currentMSecsSinceEpoch());
		creditDismissed = CreditText::Kind::None;
		// What the balance is now: credit may arrive (auto top-up).
		refreshPlan();
		showCredit();
		if (!creditShown.empty())
			creditAttention(creditShown);
	});
	connect(session, &Session::startRefused, this, [this](const QString &code) {
		credit.startRefused(code, QDateTime::currentMSecsSinceEpoch());
		creditDismissed = CreditText::Kind::None;
		refreshPlan();
		showCredit();
		if (!creditShown.empty())
			creditAttention(creditShown);
	});
	// The plan's longest session is what the credit is measured against.
	connect(session, &Session::limitsChanged, this, &Dock::showCredit);
	suspendedCallout = new ui::Callout;
	suspendedCallout->setTone("error");
	{
		auto *mail = new ui::FitButton({tr("Contact support"), tr("Support")});
		mail->setProperty("role", "secondary");
		connect(mail, &QPushButton::clicked, this, &Dock::contactSupport);
		suspendedCallout->addAction(mail);
	}
	suspendedCallout->hide();
	startPanel->addNote(suspendedCallout);
	connect(session, &Session::suspended, this, &Dock::onSuspended);
	startPanel->addNote(idleStatus);

	// A card for while captions run, built and kept hidden (onState): what
	// it holds is given to it still, and shown by the start row and the
	// OUTPUT panel's rows.
	auto *card = new QFrame;
	card->setProperty("role", "card");
	liveCard = card;
	auto *grid = new QGridLayout(card);
	grid->setContentsMargins(12, 10, 10, 10);
	grid->setHorizontalSpacing(8);
	grid->setVerticalSpacing(4);
	auto *top = new QHBoxLayout;
	top->setSpacing(8);
	liveDot = new QLabel(QStringLiteral("●"));
	liveDot->setProperty("role", "dot");
	liveWord = ui::eyebrow(tr("Live"));
	liveClock = new QLabel;
	// Digits that do not jitter: tabular figures where Qt has them (6.7),
	// else room for the widest time.
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
	QFont clockFont = liveClock->font();
	clockFont.setFeature(QFont::Tag("tnum"), 1);
	liveClock->setFont(clockFont);
#endif
	liveClock->setMinimumWidth(liveClock->fontMetrics().horizontalAdvance(QStringLiteral("0:00:00")));
	top->addWidget(liveDot);
	top->addWidget(liveWord);
	top->addWidget(liveClock);
	top->addStretch(1);
	grid->addLayout(top, 0, 0, 1, 2);
	liveStatus = new QLabel;
	liveStatus->setWordWrap(true);
	liveStatus->setTextFormat(Qt::RichText);
	liveStatus->setOpenExternalLinks(true);
	liveListeners = ui::muted();
	liveListeners->setWordWrap(false);
	liveListeners->hide();
	grid->addWidget(liveStatus, 1, 0);
	grid->addWidget(liveListeners, 1, 1, Qt::AlignRight | Qt::AlignTop);
	// What reaches viewers, in two lines.
	auto *viewers = new QVBoxLayout;
	viewers->setContentsMargins(0, 6, 0, 0);
	viewers->setSpacing(2);
	viewers->addWidget(ui::eyebrow(tr("Viewers see")));
	viewersVideo = new QLabel;
	viewersCc = new QLabel;
	viewers->addWidget(viewersVideo);
	viewers->addWidget(viewersCc);
	// The link with every language, when there is one.
	viewersLinkName = new QLabel;
	viewers->addWidget(viewersLinkName);
	viewersLink = new ui::LinkLine;
	viewersLink->setContentsMargins(viewersLinkName->fontMetrics().horizontalAdvance(QStringLiteral("✓  ")), 0, 0, 0);
	viewers->addWidget(viewersLink);
	viewersLink->hide();
	grid->addLayout(viewers, 2, 0, 1, 2);
	// The track's level while live (Audio track is hidden then).
	auto *liveMeter = new QVBoxLayout;
	liveMeter->setContentsMargins(0, 6, 0, 0);
	liveMeter->setSpacing(4);
	liveMeterLine = ui::muted();
	liveMeterLine->setWordWrap(true);
	liveMeter->addWidget(liveMeterLine);
	liveMeterBar = new TrackMeterBar(trackReader);
	liveMeter->addWidget(liveMeterBar);
	grid->addLayout(liveMeter, 3, 0, 1, 2);
	grid->setColumnStretch(0, 1);
	card->hide();
	under->addWidget(card);
	liveTick = new QTimer(this);
	liveTick->setInterval(1000);
	connect(liveTick, &QTimer::timeout, this, &Dock::tickLive);

	// The cut at the plan's longest session: a countdown, or that an
	// upgrade moved it. In the dock only, never in the stream.
	cutoffCallout = new ui::Callout;
	cutoffButton = new ui::FitButton({});
	cutoffButton->setProperty("role", "secondary");
	connect(cutoffButton, &QPushButton::clicked, this, [this]() { followCutLink(cutoffLink); });
	cutoffCallout->addAction(cutoffButton);
	cutoffCallout->hide();
	under->addWidget(cutoffCallout);
	connect(session, &Session::cutoffChanged, this, &Dock::showCutoff);

	// VocalStack's warnings and errors while live, one callout each.
	noticesBox = new QVBoxLayout;
	noticesBox->setSpacing(6);
	under->addLayout(noticesBox);
	v->addLayout(under);

	// The transcription in VocalStack: open it, or share it.
	// A panel of its own, as INPUT and OUTPUT are, its name at the top.
	transcriptBlock = new QWidget;
	auto *tOuter = new QVBoxLayout(transcriptBlock);
	tOuter->setContentsMargins(0, GAP_SECTION, 0, 0);
	auto *tPanel = new QFrame;
	tPanel->setProperty("role", "section");
	tOuter->addWidget(tPanel);
	auto *tv = new QVBoxLayout(tPanel);
	tv->setContentsMargins(PANEL_PAD, PANEL_PAD - 4, PANEL_PAD - 4, PANEL_PAD);
	tv->setSpacing(8);
	transcriptEyebrow = ui::eyebrow(tr("Last transcript"));
	transcriptEyebrow->setWordWrap(true); // with how long it was, two lines in a narrow dock
	{
		QFont f = transcriptEyebrow->font();
		f.setWeight(QFont::Bold);
		f.setLetterSpacing(QFont::AbsoluteSpacing, letter_space(1.2));
		transcriptEyebrow->setFont(f);
		transcriptEyebrow->setProperty("role", "sectiontitle");
	}
	transcriptHead = new QWidget;
	auto *th = new QHBoxLayout(transcriptHead);
	th->setContentsMargins(0, 0, 0, 0);
	th->addWidget(transcriptEyebrow, 1, Qt::AlignVCenter);
	auto *closeTranscript = new QToolButton;
	closeTranscript->setText(QStringLiteral("✕"));
	closeTranscript->setToolTip(tr("Dismiss"));
	closeTranscript->setAccessibleName(tr("Dismiss"));
	closeTranscript->setFixedSize(26, 26);
	closeTranscript->setCursor(Qt::PointingHandCursor);
	closeTranscript->setProperty("role", "dismiss");
	connect(closeTranscript, &QToolButton::clicked, this, [this]() {
		justEnded.clear();
		updateLinks();
	});
	th->addWidget(closeTranscript, 0, Qt::AlignVCenter);
	tv->addWidget(transcriptHead);
	// Its buttons: each says its words in full or fewer as it is wide
	// (ui::FitButton), and the first two stand side by side or one over
	// the other (fitTranscript), so they never make the page wider than
	// the dock.
	transcriptActions = new QWidget;
	auto *actions = new QVBoxLayout(transcriptActions);
	actions->setContentsMargins(0, 0, 0, 0);
	actions->setSpacing(8);
	transcriptButtons = new QBoxLayout(QBoxLayout::LeftToRight);
	transcriptButtons->setSpacing(6);
	openButton = new ui::FitButton({tr("Open transcript ↗"), tr("Open ↗")});
	openButton->setProperty("role", "secondary");
	connect(openButton, &QPushButton::clicked, this, &Dock::openTranscription);
	// The last form of each is one word: two words of a language whose words
	// are long are wider than the narrowest dock.
	copyLinkButton = new ui::FitButton({tr("Copy transcript link"), tr("Copy link"), tr("Copy")});
	copyLinkButton->setProperty("role", "secondary");
	copyLinkButton->setToolTip(tr("Copy a link anyone can read the transcript with"));
	connect(copyLinkButton, &QPushButton::clicked, this, &Dock::copyTranscriptLink);
	transcriptButtons->addWidget(openButton, 1);
	transcriptButtons->addWidget(copyLinkButton, 1);
	// The buttons as wide as the title above them, not the ✕'s inset.
	transcriptButtons->setContentsMargins(0, 0, 4, 0);
	actions->addLayout(transcriptButtons);
	youtubeButton = new ui::FitButton({tr("Copy for YouTube"), tr("For YouTube"), QStringLiteral("YouTube")});
	youtubeButton->setProperty("role", "secondary");
	youtubeButton->setToolTip(tr("Copy the title, summary and chapters, for a video's description. Chapter times "
				     "count from the start of the session."));
	connect(youtubeButton, &QPushButton::clicked, this, &Dock::copyForYouTube);
	auto *ytRow = new QHBoxLayout;
	ytRow->setContentsMargins(0, 0, 4, 0);
	ytRow->addWidget(youtubeButton);
	actions->addLayout(ytRow);
	transcriptActions->installEventFilter(this);
	tv->addWidget(transcriptActions);
	v->addWidget(transcriptBlock);
	v->addStretch(1);
	mainPage = scrolling(content);
	mainPage->viewport()->installEventFilter(this);
	pv->addWidget(mainPage, 1);
	pv->addSpacing(12);
	pv->addWidget(startPanel);

	// Pinned below: a newer release.
	updateCallout = new ui::Callout;
	updateCallout->hide();
	updateButton = new QPushButton(tr("Update now"));
	updateButton->setProperty("role", "secondary");
	connect(updateButton, &QPushButton::clicked, this, [this]() {
		updateWanted = true;
		showUpdate();
	});
	updateCallout->addAction(updateButton);
	restartButton = new QPushButton(tr("Restart OBS"));
	restartButton->setProperty("role", "secondary");
	restartButton->hide();
	connect(restartButton, &QPushButton::clicked, this, &Dock::restartObs);
	updateCallout->addAction(restartButton);
	restartLapse = new QTimer(this);
	restartLapse->setSingleShot(true);
	restartLapse->setInterval(30 * 1000);
	connect(restartLapse, &QTimer::timeout, this, [this]() {
		// OBS is still open: its quit was cancelled.
		restartWanted = false;
		showUpdate();
	});
	connect(updateCallout, &ui::Callout::dismissed, this, [this]() {
		updateDismissed = updateNoticeText;
		showUpdate();
	});
	connect(updateCallout, &ui::Callout::linkActivated, this,
		[](const QString &url) { QDesktopServices::openUrl(QUrl(url)); });
	updateSpin = new QTimer(this);
	updateSpin->setInterval(90);
	connect(updateSpin, &QTimer::timeout, this, [this]() {
		updateSpinFrame++;
		showUpdate();
	});
	auto *pinned = new QVBoxLayout;
	pinned->setContentsMargins(0, 8, 0, 0);
	pinned->addWidget(updateCallout);
	pv->addLayout(pinned);
	return page;
}

// ---------------------------------------------------------------- settings

QWidget *Dock::buildSettings()
{
	auto *page = new QWidget;
	auto *outer = new QVBoxLayout(page);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(GAP_FIELD);
	QLabel *heading;
	outer->addWidget(pageHeader(&heading, nullptr));
	heading->setText(tr("Settings"));
	settingsLiveNote = ui::muted(tr("Some settings can't change while captions run."));
	set_level(settingsLiveNote, "warn");
	settingsLiveNote->hide();
	outer->addWidget(settingsLiveNote);
	new QShortcut(QKeySequence(Qt::Key_Escape), page, this, [this]() { goBack(); }, Qt::WidgetWithChildrenShortcut);

	auto *content = new QWidget;
	auto *v = new QVBoxLayout(content);
	v->setContentsMargins(0, 0, 4, 0);
	v->setSpacing(GAP_LABEL);
	// A section: its title above a card.
	auto section = [v](const QString &title, bool first = false) {
		if (!first)
			v->addSpacing(GAP_SECTION - GAP_LABEL);
		v->addWidget(ui::eyebrow(title));
		auto *card = new ui::Card;
		v->addWidget(card);
		return card;
	};

	// Account, first. The workspace is the header's.
	auto *ac = section(tr("Account"), true);
	signOutButton = new QPushButton(tr("Sign out"));
	signOutButton->setProperty("role", "secondary");
	connect(signOutButton, &QPushButton::clicked, this, [this]() { signOut(QString()); });
	auto *accountRow = ui::settingRow(QString(), QString(), signOutButton);
	auto *accountTexts = static_cast<QVBoxLayout *>(accountRow->box()->itemAt(0)->layout());
	settingsAccount = static_cast<QLabel *>(accountTexts->itemAt(0)->widget());
	signOutNote = ui::muted(tr("Stop captions to sign out."));
	signOutNote->hide();
	accountTexts->addWidget(signOutNote);
	ac->addRow(accountRow);

	// Support: contact the team or follow a request.
	auto *su = section(tr("Support"));
	auto *supportButton = new QPushButton(tr("Open"));
	supportButton->setProperty("role", "secondary");
	connect(supportButton, &QPushButton::clicked, this, [this]() {
		pages->setCurrentIndex(SupportPage);
		support->showList();
	});
	auto *supportRow = ui::settingRow(tr("Support"), QString(), supportButton);
	auto *supportTexts = static_cast<QVBoxLayout *>(supportRow->box()->itemAt(0)->layout());
	supportNote = ui::muted(tr("Contact the team or follow a request."));
	supportNote->setWordWrap(true);
	supportTexts->addWidget(supportNote);
	supportDot = new QLabel(QStringLiteral("●"));
	supportDot->setProperty("role", "dot");
	supportDot->setProperty("level", "live");
	supportDot->setAccessibleName(tr("New reply"));
	supportDot->hide();
	supportRow->box()->insertWidget(1, supportDot, 0, Qt::AlignVCenter);
	su->addRow(supportRow);

	// The transcript in VocalStack: its name, and its lock.
	auto *tx = section(tr("Transcript"));
	auto *nameBlock = new QVBoxLayout;
	nameBlock->setSpacing(GAP_LABEL);
	nameBlock->addWidget(new QLabel(tr("Name", "of a transcript")));
	nameEdit = new QLineEdit;
	nameEdit->setPlaceholderText(tr("OBS on %1").arg(host_name()));
	nameEdit->setText(settings.transcriptionName);
	connect(nameEdit, &QLineEdit::editingFinished, this, [this]() {
		settings.transcriptionName = nameEdit->text().trimmed().left(200);
		settings.save();
	});
	nameBlock->addWidget(nameEdit);
	nameBlock->addWidget(ui::muted(tr("Optional. What the transcript is called in VocalStack.")));
	tx->addLayoutRow(nameBlock);
	lockBox = new ui::Switch;
	lockBox->setChecked(settings.locked);
	connect(lockBox, &ui::Switch::toggled, this, [this](bool on) {
		settings.locked = on;
		settings.save();
	});
	tx->addRow(ui::settingRow(tr("Lock against deletion"),
				  tr("It can't be deleted from the dashboard until unlocked."), lockBox));

	// Subtitles beside OBS's recordings.
	auto *rc = section(tr("Recordings"));
	subtitlesSwitch = new ui::Segmented;
	subtitlesSwitch->addOption(tr("Off"), "off");
	subtitlesSwitch->addOption(tr("SRT"), "srt");
	subtitlesSwitch->addOption(tr("SRT + VTT"), "srt+vtt");
	subtitlesSwitch->setValue(settings.subtitles.isEmpty() ? "off" : settings.subtitles);
	subtitleLangBox = new QComboBox;
	// Beside its name, wide enough for most languages' names; under it in a
	// narrow dock, as wide as the row, which may be less than that: it
	// elides its own words.
	subtitleLangBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	subtitleLangBox->setMinimumContentsLength(10);
	subtitleLangBox->setMinimumWidth(96);
	connect(subtitlesSwitch, &ui::Segmented::changed, this, [this](const QVariant &value) {
		settings.subtitles = value.toString();
		settings.save();
		subtitleLangBox->setEnabled(settings.subtitles != "off");
	});
	connect(subtitleLangBox, &QComboBox::activated, this, [this]() {
		settings.subtitleLanguage = subtitleLangBox->currentData().toString();
		settings.save();
	});
	auto *subBlock = new QVBoxLayout;
	subBlock->setSpacing(6);
	auto *subName = new QLabel(tr("Subtitles beside recordings"));
	subName->setWordWrap(true);
	subBlock->addWidget(subName);
	subBlock->addWidget(subtitlesSwitch);
	subBlock->addWidget(ui::muted(tr("When an OBS recording stops, a subtitle file with the same name is saved "
					 "next to it, timed to the recording.")));
	rc->addLayoutRow(subBlock);
	rc->addRow(ui::settingRow(tr("Also translated into"), QString(), subtitleLangBox));

	// The plugin's sources.
	auto *sc = section(tr("In your scene"));
	auto *sceneNote = ui::muted(tr("Add these from the + under Sources. Unlike My preview, they show in your "
				       "stream and recordings.<br><br><b>VocalStack Captions</b>: live captions, in the "
				       "language you pick, styled as you like.<br><b>VocalStack Broadcast Link</b>: a QR "
				       "code of the broadcast's viewer link, and how many are listening."));
	sceneNote->setTextFormat(Qt::RichText);
	sceneNote->setWordWrap(true);
	sc->addRow(sceneNote);

	// Updates: the one choice here. Starting with OBS is set where Start
	// is (StartPanel).
	auto *be = section(tr("Updates"));
	autoUpdateBox = new ui::Switch;
	autoUpdateBox->setChecked(settings.autoUpdate);
	connect(autoUpdateBox, &ui::Switch::toggled, this, [this](bool on) {
		settings.autoUpdate = on;
		settings.save();
		showUpdate();
	});
	be->addRow(ui::settingRow(tr("Update automatically"), tr("Installs while idle; restart OBS to use it."),
				  autoUpdateBox));

	subtitleLangBox->setEnabled(settings.subtitles != "off");

	// Version.
	auto *ab = section(tr("About"));
	// In a dock too narrow for its words under the version: Check updates.
	checkUpdatesButton = new ui::FitButton({tr("Check for updates"), tr("Check updates")});
	checkUpdatesButton->setProperty("role", "secondary");
	connect(checkUpdatesButton, &QPushButton::clicked, this, [this]() {
		// An update installed: this is Restart OBS.
		if (updater->step() == Updater::Step::Installed && Updater::canRestart()) {
			restartObs();
			return;
		}
		// A newer release waiting: this is Update now.
		if (updater->age() != Updater::Age::Current && updater->step() == Updater::Step::Idle) {
			updateWanted = true;
			showUpdate();
			return;
		}
		checkWanted = true;
		checkUpdatesButton->setEnabled(false);
		checkUpdatesResult->setText(tr("Checking…"));
		updater->check(true);
		if (updater->step() != Updater::Step::Checking)
			showUpdate(); // busy downloading or installing: say so now
	});
	auto *aboutRow = ui::settingRow(tr("VocalStack for OBS %1").arg(PLUGIN_VERSION), QString(), checkUpdatesButton);
	checkUpdatesResult = ui::muted();
	static_cast<QVBoxLayout *>(aboutRow->box()->itemAt(0)->layout())->addWidget(checkUpdatesResult);
	ab->addRow(aboutRow);

	v->addStretch(1);

	outer->addWidget(scrolling(content), 1);
	return page;
}

// ---------------------------------------------------------------- state

void Dock::setOverlay(CaptionOverlay *o)
{
	overlay = o;
	if (overlay)
		overlay->setBackground(QColor(settings.captionBackground));
}

// The swatch shows the caption box's colour; Reset when it is not the
// default.
void Dock::showCaptionColor()
{
	const QColor c = settings.captionBackground.isEmpty() ? QColor(10, 12, 41, 190) : QColor(settings.captionBackground);
	captionColorButton->setStyleSheet(QStringLiteral("QToolButton { background: rgba(%1,%2,%3,%4); border: 1px solid "
							 "rgba(128,128,128,120); border-radius: 14px; }")
						  .arg(c.red())
						  .arg(c.green())
						  .arg(c.blue())
						  .arg(c.alpha()));
	captionColorButton->setToolTip(tr("Caption background: %1 at %2 %").arg(c.name()).arg(qRound(c.alphaF() * 100)));
	captionColorReset->setVisible(!settings.captionBackground.isEmpty());
	showMoreCaptions();
	if (overlay)
		overlay->setBackground(QColor(settings.captionBackground));
}

// More options' panel at the width the page has: its padding at the
// sides, or less of it in a dock so narrow that Detect speakers' widest
// choice would be cut.
void Dock::fitMoreCaptions()
{
	if (!mainPage || !moreBody)
		return;
	const QMargins now = moreBody->contentsMargins();
	const int holds = moreBody->minimumSize().width() - now.left() - now.right();
	// What the page leaves the panel: its viewport, less the margins and
	// borders of everything the panel is in.
	int room = mainPage->viewport()->width();
	for (QWidget *w = moreBody->parentWidget()->parentWidget(); w; w = w->parentWidget()) {
		QMargins around = w->contentsMargins();
		if (w->layout())
			around += w->layout()->contentsMargins();
		room -= around.left() + around.right();
		if (w == mainPage->widget())
			break;
	}
	const int side = room >= holds + 2 * MORE_PAD ? MORE_PAD : MORE_PAD_NARROW;
	if (now.left() != side)
		moreBody->setContentsMargins(side, now.top(), side, now.bottom());
}

// More options, folded: what its choices are, beside its chevron.
void Dock::showMoreCaptions()
{
	// Only what differs from the default: Detect speakers Off (VocalStack's
	// default, whatever a broadcast says), the standard background.
	const QString byDefault = QStringLiteral("off");
	const QString current = settings.speakerLabels.isEmpty() ? QStringLiteral("off") : settings.speakerLabels;
	QStringList changed;
	if (current != byDefault)
		changed << (current == QLatin1String("on") ? tr("Detect speakers: always")
							   : tr("Detect speakers: when needed"));
	if (!settings.captionBackground.isEmpty())
		changed << tr("Own background");
	moreCaptionsButton->setSummary(changed.join(QStringLiteral(" · ")));
}

void Dock::setTranscriptPanel(TranscriptPanel *panel)
{
	transcriptPanel = panel;
	connect(session, &Session::transcriptLine, panel, &TranscriptPanel::setLine);
	connect(session, &Session::transcriptRemoved, panel, &TranscriptPanel::removeLines);
	connect(session, &Session::transcriptCleared, panel, &TranscriptPanel::clear);
	connect(session, &Session::speakerLabels, panel, &TranscriptPanel::setSpeakerLabels);
}

void Dock::onStatus(const QString &text, Session::Level level)
{
	if (level != Session::Level::Ok)
		obs_log(LOG_WARNING, "%s", text.toUtf8().constData());
	if (session->state() == Session::State::Idle) {
		// A clean stop says itself in the transcript's heading instead.
		const QString shown = level == Session::Level::Ok ? QString() : text;
		idleStatus->setText(shown);
		set_level(idleStatus, level_name(level));
		idleStatus->setVisible(!shown.isEmpty());
		return;
	}
	liveStatus->setText(text);
	set_level(liveStatus, level_name(level));
	liveLevel = level;
	// Under Stop, only when something is wrong ("Hearing …" is not said),
	// and not while starting: Stop already says Connecting….
	const QString shown =
		level == Session::Level::Ok || session->state() == Session::State::Starting ? QString() : text;
	idleStatus->setText(shown);
	set_level(idleStatus, level_name(level));
	idleStatus->setVisible(!shown.isEmpty());
	tickLive();
}

// The live card's dot and word (coral, with a slow pulse while all is well;
// amber while connecting or warning; red on a failure) and the time since
// going live.
void Dock::tickLive()
{
	const Session::State s = session->state();
	liveTicks++;
	const char *level = "live";
	if (s == Session::State::Starting || liveLevel == Session::Level::Warn)
		level = "warn";
	else if (liveLevel == Session::Level::Error)
		level = "error";
	set_level(liveDot, std::strcmp(level, "live") == 0 && liveTicks % 4 == 3 ? "dim" : level);
	set_level(liveWord, level);
	liveWord->setVisible(s != Session::State::Starting);
	liveWord->setText(s == Session::State::Stopping ? tr("Stopping") : tr("Live"));
	if (s == Session::State::Live && liveSince.isValid()) {
		const qint64 secs = liveSince.elapsed() / 1000;
		liveClock->setText(QString::fromStdString(startview::clock(secs)));
		liveClock->show();
		startPanel->setLive(level, secs);
	} else {
		liveClock->hide();
		startPanel->setLive(level, -1);
	}
	showCutoff();
	showCredit();
}

// What the button of a notice about the longest session says: in full, else
// as much of it as a narrow dock has room for (ui::FitButton), so no
// language's longer words make the dock wider when the notice comes.
static QStringList upgrade_words(const QString &plan)
{
	const QString premium = Dock::tr("Premium");
	const QString name = plan.isEmpty() ? premium : plan;
	QStringList words{Dock::tr("Upgrade to %1").arg(name)};
	if (name == premium)
		words << Dock::tr("Get Premium");
	return words << name;
}

static QStringList longer_words()
{
	return {Dock::tr("Need longer? Talk to us"), Dock::tr("Talk to us")};
}

void Dock::showCutoff()
{
	const CutoffText t = session->cutoffText();
	if (t.line1.isEmpty()) {
		cutoffCallout->hide();
		return;
	}
	cutoffCallout->setTone(t.extended ? "info" : "warn");
	cutoffCallout->setBalancedText(t.line1, t.line2);
	if (t.button == CutoffText::Button::Upgrade) {
		cutoffButton->setForms(upgrade_words(t.upgradePlan));
		cutoffLink = QStringLiteral("upgrade");
	} else if (t.button == CutoffText::Button::TalkToUs) {
		cutoffButton->setForms(longer_words());
		cutoffLink = QStringLiteral("support");
	} else {
		cutoffLink.clear();
	}
	cutoffButton->setVisible(!cutoffLink.isEmpty());
	cutoffCallout->show();
}

void Dock::onCut(const CutoffText &t)
{
	settings.cutLine1 = t.line1;
	settings.cutLine2 = t.line2;
	settings.cutButton = t.button == CutoffText::Button::Upgrade    ? QStringLiteral("upgrade")
			     : t.button == CutoffText::Button::TalkToUs ? QStringLiteral("support")
									: QString();
	settings.cutUpgradePlan = t.upgradePlan;
	settings.save();
	showEndNotice();
}

void Dock::showEndNotice()
{
	if (settings.cutLine1.isEmpty() || session->state() != Session::State::Idle) {
		endCallout->hide();
		return;
	}
	endCallout->setBalancedText(settings.cutLine1, settings.cutLine2);
	if (settings.cutButton == QLatin1String("upgrade"))
		endButton->setForms(upgrade_words(settings.cutUpgradePlan));
	else if (settings.cutButton == QLatin1String("support"))
		endButton->setForms(longer_words());
	endButton->setVisible(!settings.cutButton.isEmpty());
	endCallout->show();
}

void Dock::clearEndNotice()
{
	if (settings.cutLine1.isEmpty() && settings.cutButton.isEmpty())
		return;
	settings.cutLine1.clear();
	settings.cutLine2.clear();
	settings.cutButton.clear();
	settings.cutUpgradePlan.clear();
	settings.save();
	showEndNotice();
}

// Under the title: the reason's words (an older API's whole message when
// it gave no reason), then where to turn.
void Dock::onSuspended(const Suspension &why)
{
	const QString reason = !why.reasonText.isEmpty() ? why.reasonText
			       : !why.reason.isEmpty()   ? QString()
							 : session->suspendedMessage();
	const QString mistake = tr("If you believe this was a mistake, contact support.");
	suspendedCallout->setBalancedText(tr("Your VocalStack account is suspended"),
					  reason.isEmpty() ? mistake : reason + " " + mistake);
	suspendedCallout->show();
	idleStatus->hide();
	warm->refresh();
	if (suspendedBox)
		return;
	auto *main = static_cast<QWidget *>(obs_frontend_get_main_window());
	auto *box = new QMessageBox(QMessageBox::Warning, tr("VocalStack"),
				    tr("Your VocalStack account is suspended."), QMessageBox::Close, main);
	box->setInformativeText(reason.isEmpty() ? mistake : reason + "\n\n" + mistake);
	QPushButton *contact = box->addButton(tr("Contact support"), QMessageBox::ActionRole);
	connect(contact, &QPushButton::clicked, this, &Dock::contactSupport);
	box->setAttribute(Qt::WA_DeleteOnClose);
	box->setWindowModality(Qt::NonModal);
	suspendedBox = box;
	box->show();
}

void Dock::contactSupport()
{
	const Suspension why = session->suspension();
	QDesktopServices::openUrl(
		why.mailto(settings.account, settings.workspace.personal ? QString() : settings.workspace.name));
}

// The cut's links: the plans (the Dashboard opens the upgrade), or Support.
void Dock::followCutLink(const QString &link)
{
	if (link == "upgrade") {
		QDesktopServices::openUrl(QUrl(api->appBase() + "/billing?open=premium"));
	} else if (link == "support") {
		pages->setCurrentIndex(SupportPage);
		support->showList();
	}
}

// The credit callout, from what GET /v1/billing last said and where the
// session is. While captions run it is drawn again every second (tickLive):
// its minutes count down between reads.
void Dock::showCredit()
{
	using K = CreditText::Kind;
	const Session::State s = session->state();
	const Workspace &w = settings.workspace;
	const CreditWorkspace where{w.known() && !w.personal ? w.name : QString(), w.known() && w.personal};
	CreditText t;
	if (settings.apiKey.isEmpty() || creditKey != settings.apiKey || session->isSuspended()) {
		// Signed out, another key's credit, or suspended (which has its
		// own callout): nothing.
	} else if (s == Session::State::Live) {
		// The session's own end: as VocalStack warned of it, else the
		// length asked for less the time it has run.
		int left = session->cutLeftS();
		if (left >= 0)
			left = qMax(1, left);
		else if (settings.maxDurationS > 0 && liveSince.isValid())
			left = settings.maxDurationS - int(liveSince.elapsed() / 1000);
		t = credit.live(QDateTime::currentMSecsSinceEpoch(), left, where);
	} else if (s == Session::State::Idle) {
		t = credit.idle(settings.maxDurationS, where);
	}
	// OBS's window asks for attention when a warning starts, and again when
	// it turns red.
	const int rank = !t.urgent() ? 0 : t.tone == CreditText::Tone::Error ? 2 : 1;
	if (rank > creditRank)
		creditAttention(t);
	creditRank = rank;
	if (t.kind != creditDismissed)
		creditDismissed = K::None;
	else
		t = CreditText();
	// A note before Start is read on with (scheduleCredit), but for a
	// key's usage cap, which no read of the credit lifts.
	const bool idleNote = s == Session::State::Idle && !t.empty() && t.kind != K::KeyCapped &&
			      t.kind != K::StoppedCap;
	if (idleNote != creditIdleNote) {
		creditIdleNote = idleNote;
		scheduleCredit();
	}
	creditShown = t;
	// The row over it takes the warning's colour while captions run.
	startPanel->setAlert(!t.urgent() ? "" : t.tone == CreditText::Tone::Error ? "error" : "warn");
	if (t.empty()) {
		creditCallout->hide();
		return;
	}
	creditCallout->setTone(t.tone == CreditText::Tone::Error  ? "error"
			       : t.tone == CreditText::Tone::Warn ? "warn"
								  : "info");
	creditCallout->setBalancedText(t.line1, t.line2);
	// A warning that captions are about to stop stays until credit arrives.
	creditCallout->setDismissible(!t.urgent());
	if (t.buttons != creditButtonsShown) {
		creditButtonsShown = t.buttons;
		creditAdd->setVisible((t.buttons & CreditText::AddCredit) != 0);
		creditPremium->setVisible((t.buttons & CreditText::GetPremium) != 0);
		creditTalk->setVisible((t.buttons & CreditText::TalkToUs) != 0);
		creditBilling->setVisible((t.buttons & CreditText::OpenBilling) != 0);
		creditKeys->setVisible((t.buttons & CreditText::ApiKeys) != 0);
		creditButtons->setVisible(t.buttons != 0);
		static_cast<ButtonRows *>(creditButtons)->refit();
	}
	creditCallout->show();
}

// GET /v1/billing again: with each of VocalStack's billing passes while
// captions run, and while a note about the credit shows before Start
// (credit added in the Dashboard takes it away, however it was got to and
// however much later); every few seconds once a button opened the
// Dashboard, until credit arrives or the wait is over. Not at all for a
// key that may not read billing.
void Dock::scheduleCredit()
{
	const bool fast = QDateTime::currentMSecsSinceEpoch() < creditFastUntil;
	const bool live = session->state() == Session::State::Live;
	if (shuttingDown || settings.apiKey.isEmpty() || credit.denied() || (!fast && !live && !creditIdleNote)) {
		creditPoll->stop();
		return;
	}
	const int every = fast ? CREDIT_AFTER_CLICK_MS : CREDIT_PASS_S * 1000;
	if (!creditPoll->isActive() || creditPoll->interval() != every)
		creditPoll->start(every);
}

// A button of the credit callout: its page in the Dashboard, for this
// workspace; Talk to us is the dock's own Support page.
void Dock::followCreditButton(CreditText::Button button)
{
	if (button == CreditText::TalkToUs) {
		followCutLink(QStringLiteral("support"));
		return;
	}
	QDesktopServices::openUrl(QUrl(credit_link(api->appBase(), button, settings.workspace.id)));
	// A key cannot read its own usage cap: nothing to wait for.
	if (button == CreditText::ApiKeys)
		return;
	creditFastUntil = QDateTime::currentMSecsSinceEpoch() + CREDIT_AFTER_CLICK_FOR_MS;
	scheduleCredit();
}

// A credit warning asks for attention the quiet way: OBS's taskbar button
// flashes, or its Dock icon bounces (nothing while OBS is the window in
// use). Never a sound, a tray balloon or anything in a scene: a display
// capture would broadcast them.
void Dock::creditAttention(const CreditText &t)
{
	auto *main = static_cast<QWidget *>(obs_frontend_get_main_window());
	if (main)
		QApplication::alert(main);
	if (CREDIT_WARNING_EXTRA == CreditWarningExtra::ShowDock) {
		bringToFront();
	} else if (CREDIT_WARNING_EXTRA == CreditWarningExtra::BoxOnObs && main && !creditBox) {
		auto *box = new QMessageBox(QMessageBox::Warning, tr("VocalStack"), t.line1, QMessageBox::Close, main);
		box->setInformativeText(t.line2);
		box->setAttribute(Qt::WA_DeleteOnClose);
		box->setWindowModality(Qt::NonModal);
		creditBox = box;
		box->show();
	}
}

void Dock::showNotices(const QStringList &warnings, const QStringList &errors)
{
	currentNotices = errors + warnings;
	// Later, not now: a callout's own ✕ may be what called this.
	while (QLayoutItem *item = noticesBox->takeAt(0)) {
		if (QWidget *w = item->widget()) {
			w->hide();
			w->deleteLater();
		}
		delete item;
	}
	auto add = [this, warnings, errors](const QString &note, const char *tone) {
		if (dismissedNotices.contains(note))
			return;
		obs_log(LOG_WARNING, "%s", note.toUtf8().constData());
		auto *c = new ui::Callout;
		c->setTone(tone);
		c->setText(note.toHtmlEscaped());
		connect(c, &ui::Callout::dismissed, this, [this, note, warnings, errors]() {
			dismissedNotices.append(note);
			showNotices(warnings, errors);
		});
		noticesBox->addWidget(c);
	};
	for (const QString &note : errors)
		add(note, "error");
	for (const QString &note : warnings)
		add(note, "warn");
}

// Right of SPOKEN LANGUAGE: while live on Auto detect, the language heard
// so far; nothing otherwise.
void Dock::showHeard()
{
	const bool live = session->state() == Session::State::Live || session->state() == Session::State::Starting;
	if (!live || !settings.spokenLanguage.isEmpty()) {
		heardLabel->setFullText(QString());
		heardLabel->setToolTip(QString());
		return;
	}
	// "ⓘ Auto detect: 🇬🇧 English", in the heading's grey; hover says more.
	const QString code = heard.shown();
	QString lang;
	if (code.isEmpty()) {
		lang = tr("listening…");
	} else {
		const QString flag = languageFlags.value(code);
		lang = (flag.isEmpty() ? QString() : flag + QLatin1Char(' ')) + languageName(code);
	}
	heardLabel->setFullText(QStringLiteral("ⓘ ") + tr("Auto detect: %1").arg(lang));
	QStringList lines;
	for (const auto &[c, n] : heard.all())
		lines << QStringLiteral("%1 %2").arg(languageName(c)).arg(n);
	heardLabel->setToolTip((lines.isEmpty() ? tr("Nothing said yet.")
						: tr("Lines heard so far: %1.").arg(lines.join(QStringLiteral(", ")))) +
			       QLatin1Char(' ') + tr("Pick a language to set it yourself, even while captions run."));
}

// While live, under the broadcast: what the page does not show.
void Dock::updateLiveSummary()
{
	// INPUT stays on screen while live: only the script is said here.
	liveSummary->setText(session->followingScript().isEmpty() ? QString() : tr("Following the script"));
}

void Dock::onState(Session::State s)
{
	const bool idle = s == Session::State::Idle;
	const bool stopping = s == Session::State::Stopping;
	if (stopping && liveSince.isValid())
		lastDurationS = liveSince.elapsed() / 1000;
	startPanel->setPhase(start_phase(s));

	if (s == Session::State::Starting) {
		clearEndNotice();
		dismissedNotices.clear();
		lastDurationS = -1;
		justEnded.clear();
		liveStatus->setText(tr("Connecting…"));
		heard.clear();
		set_level(liveStatus, "warn");
		liveLevel = Session::Level::Warn;
		liveListeners->hide();
		// Translate: the choice asked for afresh (one refused last time
		// too).
		applyTranslate(TranslateEvent::Starting);
		// The credit, as it is at Start.
		credit.sessionStarting();
		creditDismissed = CreditText::Kind::None;
		refreshPlan();
	}
	// Idle shows nothing refused; the choice is asked for (and saved)
	// again for the next Start.
	if (idle)
		applyTranslate(TranslateEvent::Stopped);
	if (s == Session::State::Live && !liveSince.isValid()) {
		liveSince.start();
		credit.sessionLive(QDateTime::currentMSecsSinceEpoch());
	}
	if (idle) {
		// What the session left of the credit.
		if (liveSince.isValid() && !shuttingDown)
			refreshPlan();
		liveSince.invalidate();
		credit.sessionOver();
	}
	scheduleCredit();
	// The live card is not shown. Its facts show elsewhere: Stop says that
	// captions run and for how long; the OUTPUT panel's rows where they
	// go, the Viewer link row with the link and how many have it open;
	// and a warning shows under Stop.
	liveCard->hide();
	showHeard();
	showEndNotice();
	if (!idle) {
		idleStatus->hide();
		liveTick->start();
		tickLive();
	} else {
		liveTick->stop();
		showCredit();
	}
	showPreviewToggle();

	// INPUT stays while live. The spoken language can change while live
	// (not while starting or stopping); what is sent and the track cannot.
	// Never greyed out: a change while connecting is sent once live, one
	// while stopping is for the next transcription.
	sendSwitch->setEnabled(idle);
	changeTrackButton->setEnabled(idle);
	if (!idle && trackOpen)
		setTrackOpen(false);
	// The sample is for before going live (fitOnVideo hides its link).
	if (!idle)
		setSample(false);
	showOnVideo();
	scriptBlock->setVisible(idle && !scripts.isEmpty());
	// The script just recorded is no longer offered.
	if (idle && !settings.broadcastId.isEmpty())
		loadScripts();
	updateLiveSummary();
	liveSummary->setVisible(!idle && !liveSummary->text().isEmpty());
	// The broadcast, likewise: never greyed out.
	for (QWidget *w : std::initializer_list<QWidget *>{lockBox,
							  nameEdit, signOutButton})
		w->setEnabled(idle);
	settingsLiveNote->setVisible(!idle);
	signOutNote->setVisible(!idle);
	showWorkspace();
	updateFollowHint();
	updateLinks();
	showStreamLink();
	showUpdate(); // idle again: an update waiting may install
	// Starting: canStart false; back to idle: true again if still in use.
	warm->refresh();
}

void Dock::checkCaptionScenes()
{
	if (shuttingDown)
		return; // the scenes are going
	const bool program = captions_in_program_scene(), preview = captions_in_preview_scene();
	const bool hidden = !program && captions_hidden_in_program_scene();
	// The link's QR code in the scene: its row says so.
	if (const bool link = link_in_program_scene(); link != linkInProgram) {
		linkInProgram = link;
		showStreamLink();
	}
	// Translate: the sources read again (one added, changed in Properties,
	// another scene collection).
	applyTranslate(TranslateEvent::Look);
	if (sceneChecked && program == captionsInProgram && preview == captionsInPreview &&
	    hidden == captionsHiddenInProgram) {
		showOnVideo(); // Studio mode and going on air change what it says on hover
		return;
	}
	sceneChecked = true;
	captionsHiddenInProgram = hidden;
	const bool wasShown = previewCaptionsShown();
	captionsInProgram = program;
	captionsInPreview = preview;
	if (wasShown && !previewCaptionsShown() && overlay)
		overlay->setCaption(QString(), QString());

	// Captions in the collection: this install has had them on the video
	// (the first Start puts them there only for one that never did).
	if (!settings.captionsPlaced && (program || preview || hidden || captions_source_exists()))
		markCaptionsPlaced();
	if (sampleOn)
		setSample(true); // its line says where it shows, and the overlay follows
	showOnVideo();
	showPreviewToggle();
	showViewersSee();
}

// On video: its switch as the program scene is (the captions in it and
// showing), what flicking it does said on hover, and under it, while it is
// on, its Translate, Style and Sample.
void Dock::showOnVideo()
{
	if (!onVideoSwitch)
		return;
	OnVideoIn in;
	in.inProgram = captionsInProgram;
	in.hiddenInProgram = captionsHiddenInProgram;
	in.studio = obs_frontend_preview_program_mode_active();
	const OnVideoView v = on_video_view(in);
	using A = OnVideoView::Action;
	const bool onAir = obs_frontend_streaming_active() || obs_frontend_recording_active();
	// Add QR code goes where the captions go: its words say so too.
	if (linkOffer)
		linkOffer->setProgram(in.studio, onAir);
	{
		// Set here, not by the person: no toggled() for it.
		const QSignalBlocker quiet(onVideoSwitch);
		onVideoSwitch->setChecked(v.action == A::InScene);
	}
	onVideoSwitch->setToolTip(v.action == A::InScene	 ? tr("Hide the captions in this scene")
				  : v.action == A::Show		 ? tr("Show the hidden captions in this scene")
				  : v.action != A::AddToProgram ? tr("Add VocalStack Captions to this scene, so they show on your stream")
				  : onAir			 ? tr("Goes on air right away")
								 : tr("Adds to the Program scene"));
	// A sample shows on the captions in the scene: none without them.
	if (v.action != A::InScene && sampleOn)
		setSample(false);
	fitOnVideo(); // Sample comes and goes with captions running
	onVideoBox->setVisible(v.action == A::InScene);
}

// On video's switch, flicked, by the scene as it is at that moment (not as
// the last look, up to a second ago, had it). On: the captions put in the
// program scene (those it holds shown where they are, in a group or a
// nested scene too, the ones this switch hid before any other, rather than
// a second copy on top; else the source added; in Studio mode, on the
// Program scene). Off: the items the scene shows hidden where they are, the
// source, its place and its look kept. The switch then says what the scene
// shows: off again where there was no scene to add to.
void Dock::setOnVideo(bool on)
{
	if (on) {
		if (add_captions_to_scene(translate.choice))
			markCaptionsPlaced();
	} else {
		hide_captions_in_program_scene();
	}
	checkCaptionScenes();
	showOnVideo();
}

// This install has had the captions on the video: the first Start never
// puts them there again.
void Dock::markCaptionsPlaced()
{
	if (settings.captionsPlaced)
		return;
	settings.captionsPlaced = true;
	settings.save();
}

void Dock::markStartedByHand()
{
	if (settings.startedByHand)
		return;
	settings.startedByHand = true;
	settings.save();
	updateFollowHint();
}

// Captions running, started by hand (the button, Start now or a hotkey;
// never with OBS's stream or recording, which nobody asked for just then:
// the session is live, so the start was not refused and did not fail) on
// an install that never had them on the video, with nothing
// else set to carry them (src/caption-plan.hpp): put in the program scene,
// as On video's switch does. Only then is it done for good: with no scene
// to add to, or a start that came to nothing, it is still to do.
void Dock::placeCaptionsAtFirstStart()
{
	FirstStart first;
	first.byHand = startByHand;
	first.placed = settings.captionsPlaced;
	first.sourceExists = captions_source_exists();
	first.closedCaptions = !ccChoice().off();
	// The row's switch, not languages chosen for a link that is off.
	first.viewerLink = settings.playerLink && linkWanted(captionPlan());
	first.broadcast = !settings.broadcastId.isEmpty();
	if (first.sourceExists) {
		markCaptionsPlaced();
		return;
	}
	if (!place_captions_at_first_start(first) || !add_captions_to_scene(translate.choice))
		return;
	markCaptionsPlaced();
	checkCaptionScenes();
	showOnVideo();
}

// On video's Translate, one step (src/captions-strip.hpp): the sources, the session
// and the chip brought in line with what happened.
void Dock::applyTranslate(TranslateEvent ev, const QString &lang)
{
	if (!translateBox)
		return;
	const TranslateStep r = translate_step(translate, captions_languages(), settings.captionLanguage, ev, lang);
	translate = r.state;
	// Closing: the sources are being released, nothing written to them.
	// Each write below skips a source that already has its value.
	if (r.setSources && !shuttingDown)
		set_captions_language(translate.choice);
	if (r.keepUnset && !shuttingDown)
		fill_captions_language(QString());
	if (r.fillUnset && !shuttingDown)
		fill_captions_language(translate.choice);
	if (r.ask)
		session->setCaptionLanguage(translate.choice); // saved; My preview's feed follows, live too
	if (r.ask || r.choiceChanged)
		showPreviewToggle();
	// A sample showing: in the new language.
	if (r.choiceChanged && sampleOn)
		setSample(true);
	showTranslate();
}

// On video's Translate's list: as spoken, then English and OBS's own language, then every
// language VocalStack translates into.
void Dock::fillTranslateBox()
{
	const QSignalBlocker quiet(translateBox);
	translateBox->clear();
	translateBox->addItem(tr("As spoken"), QString());
	const QStringList first = translateQuickPicks();
	if (!translationLanguages.isEmpty()) {
		translateBox->insertSeparator(translateBox->count());
		for (const QString &code : first)
			for (const auto &[name, c] : translationLanguages)
				if (c.compare(code, Qt::CaseInsensitive) == 0)
					translateBox->addItem(name, c);
		translateBox->insertSeparator(translateBox->count());
		for (const auto &[name, code] : translationLanguages)
			translateBox->addItem(name, code);
	} else if (!translate.choice.isEmpty()) {
		// Not loaded yet: the choice stays choosable.
		translateBox->addItem(translate.choice, translate.choice);
	}
	ui::setLanguageFlags(translateBox, languageFlags, {{QString(), QStringLiteral("🌐")}});
	translateBox->setFlags(languageFlags);
	showTranslate();
}

// Translate's quick picks: English, and OBS's own language when VocalStack
// translates into it.
QStringList Dock::translateQuickPicks() const
{
	QStringList first{QStringLiteral("en")};
	const QString obsLang = QString::fromUtf8(obs_get_locale());
	for (const QString &code : {obsLang, obsLang.section('-', 0, 0)}) {
		bool offered = false;
		for (const auto &l : translationLanguages)
			offered = offered || l.second.compare(code, Qt::CaseInsensitive) == 0;
		if (offered && !first.contains(code, Qt::CaseInsensitive)) {
			first << code;
			break;
		}
	}
	return first;
}

// A language picker closed: the keys back on the chip that opened it.
static void focus_back_on_close(QDialog *picker, QWidget *chip)
{
	if (!picker || !chip)
		return;
	QObject::connect(picker, &QDialog::finished, chip, [chip]() {
		chip->window()->activateWindow();
		chip->setFocus(Qt::OtherFocusReason);
	});
}

// The spoken language's picker, over the OBS window (or the dock's, when
// it floats): Auto detect above every language VocalStack transcribes.
// Live too: chooseSpoken sends the change to the transcription.
void Dock::openSpokenPicker()
{
	// Not loaded yet (offline at start): asked for again, for next time.
	if (spokenLanguages.isEmpty())
		loadLists();
	QPointer<Dock> self(this);
	spokenPicker = ui::showLanguagePicker(this, static_cast<QWidget *>(obs_frontend_get_main_window()),
					      spokenPickerSetup(), [self](const QString &code) {
						      if (self)
							      self->chooseSpoken(code);
					      });
	focus_back_on_close(spokenPicker, spokenBox);
}

ui::LanguagePickerSetup Dock::spokenPickerSetup() const
{
	ui::LanguagePickerSetup setup;
	setup.title = tr("Spoken language");
	setup.pinned << ui::LanguagePickerOption{tr("Auto detect"), QString(), QStringLiteral("🌐")};
	for (const auto &[name, code] : spokenLanguages)
		setup.languages << ui::LanguagePickerOption{name, code, languageFlags.value(code)};
	setup.current = spokenBox->currentData().toString();
	return setup;
}

// Translate's picker: Off and the quick picks above every language
// VocalStack translates into.
void Dock::openTranslatePicker()
{
	if (translationLanguages.isEmpty())
		loadLists();
	QPointer<Dock> self(this);
	translatePicker = ui::showLanguagePicker(this, static_cast<QWidget *>(obs_frontend_get_main_window()),
						 translatePickerSetup(), [self](const QString &code) {
							 if (self)
								 self->chooseTranslation(code);
						 });
	// Back to the chip it was opened from: On video's, or My preview's.
	focus_back_on_close(translatePicker,
			    previewTranslateBox && previewTranslateBox->isVisible() ? previewTranslateBox : translateBox);
}

ui::LanguagePickerSetup Dock::translatePickerSetup() const
{
	ui::LanguagePickerSetup setup;
	setup.title = tr("Translate captions to");
	setup.pinned << ui::LanguagePickerOption{tr("As spoken"), QString(), QStringLiteral("🌐")};
	for (const QString &code : translateQuickPicks())
		for (const auto &[name, c] : translationLanguages)
			if (c.compare(code, Qt::CaseInsensitive) == 0)
				setup.pinned << ui::LanguagePickerOption{name, c, languageFlags.value(c)};
	for (const auto &[name, code] : translationLanguages)
		setup.languages << ui::LanguagePickerOption{name, code, languageFlags.value(code)};
	const TranslateShown t =
		translate_shown(translate_source_langs(captions_languages(), translate), translate.choice);
	setup.current = t.lang;
	setup.hasCurrent = !t.mixed;
	return setup;
}

// On video's Translate: Off, the sources' language (or the choice when
// there is no source), or Mixed; "showing as spoken" while VocalStack
// refuses it.
void Dock::showTranslate()
{
	if (!translateBox)
		return;
	const TranslateShown t =
		translate_shown(translate_source_langs(captions_languages(), translate), translate.choice);
	const bool refused = translate_refusal_shown(translate, t);
	ui::LanguageChip::Sentence s;
	s.hug = true;
	s.badge = false;
	s.lead = tr("Translate");
	if (t.mixed) {
		s.name = tr("Mixed");
		translateBox->setToolTip(tr("Your Captions sources use different languages. Pick one to set them all."));
	} else {
		translateBox->setToolTip(translate_tip());
		if (t.lang.isEmpty()) {
			s.name = tr("Off");
		} else {
			s.flag = languageFlags.value(t.lang);
			s.name = languageName(t.lang);
		}
	}
	if (refused) {
		s.tail = tr("showing as spoken");
		s.warnTail = true;
		translateBox->setToolTip(QString::fromUtf8(obs_module_text("VocalStack.Source.LanguageNote")));
	}
	if (!translateBox->view()->isVisible()) {
		// Not under the person's pointer while its list is open.
		const QSignalBlocker quiet(translateBox);
		const int at = translateBox->findData(t.lang);
		translateBox->setCurrentIndex(t.mixed || at < 0 ? -1 : at);
	}
	translateBox->setSentence(s);
	// My preview's chip: the same choice, said the same way.
	if (previewTranslateBox) {
		previewTranslateBox->setToolTip(translateBox->toolTip());
		previewTranslateBox->setSentence(s);
	}
	const QString description = refused ? tr("%1, showing as spoken").arg(s.name) : s.name;
	if (description != translateDescription) {
		translateDescription = description;
		translateBox->setAccessibleName(tr("Translate: %1").arg(description));
		translateBox->setAccessibleDescription(tr("On video"));
	}
	if (previewTranslateBox && previewTranslateBox->accessibleName() != translateBox->accessibleName()) {
		previewTranslateBox->setAccessibleName(translateBox->accessibleName());
		previewTranslateBox->setAccessibleDescription(tr("My preview"));
	}
}

static bool has_sample(const QString &lang);

// A language picked in On video's Translate: My preview, every caption
// source (live too), a source added later, and closed captions when they
// carried the language it had. Closed captions follow as their own picker
// sets them: their language only, nothing moved onto the viewer link.
void Dock::chooseTranslation(const QString &lang)
{
	const QString was = translate.choice;
	applyTranslate(TranslateEvent::Pick, lang);
	const CcChoice c = ccChoice();
	if (cc_follows_translate(c.off(), c.ccDefault, was, lang) && cc_can_default(lang))
		saveCcChoice(cc_set(c, lang));
	showPreviewToggle();
	// Before going live: the sample, in that language, where there is one.
	if (session->state() == Session::State::Idle && !lang.isEmpty() && has_sample(lang))
		setSample(true);
}

// My preview's switch: the person's choice, or off while the preview's
// scene shows the captions (their choice comes back after), when its row
// goes: they are on the video already.
void Dock::showPreviewToggle()
{
	// Set here, not by the person: no toggled() for it.
	const QSignalBlocker quiet(captionsToggle);
	const bool autoOff = captionsInPreview;
	captionsToggle->setChecked(previewCaptionsShown());
	captionsToggle->setEnabled(!autoOff);
	previewRow->setVisible(!autoOff);
	// Its Translate, while On video's is not there: the row's own height
	// alone changes with it.
	if (previewOptions)
		previewOptions->setVisible(previewCaptionsShown() && !captionsInProgram);
}

void Dock::showViewersSee()
{
	viewersVideo->setText(captionsInProgram ? tr("✓  On video") : tr("–  Not on video"));
	const CaptionPlan plan = captionPlan();
	viewersCc->setText(plan.cc ? tr("✓  Closed captions: %1").arg(languageName(plan.ccLanguage))
				   : tr("–  Closed captions: off"));
}

// A language's name ("" is As spoken: the spoken language's, once set).
QString Dock::languageName(const QString &code) const
{
	const QString c = code.isEmpty() ? settings.spokenLanguage : code;
	if (c.isEmpty())
		return tr("As spoken");
	for (const auto &[name, k] : translationLanguages)
		if (k == c)
			return name;
	for (const auto &[name, k] : spokenLanguages)
		if (k == c)
			return name;
	return c;
}

CcChoice Dock::ccChoice() const
{
	CcChoice c;
	if (settings.streamCaptions)
		c.ccDefault = settings.streamCaptionDefault;
	c.extras = settings.linkLanguages;
	return c;
}

// What is sent: by the spoken language set. What is heard on Auto detect
// changes the note under Closed captions alone (showCcNote).
CaptionPlan Dock::captionPlan() const
{
	return plan_captions(ccChoice(), settings.spokenLanguage);
}

// Closed captions' picker, over the OBS window: As spoken above every
// language, those CC can't show greyed. A click applies it, live too; the
// viewer link's languages stay as they are. Off is the row's switch.
void Dock::openCcPicker()
{
	// Not loaded yet (offline at start): asked for again, for next time.
	if (translationLanguages.isEmpty())
		loadLists();
	QPointer<Dock> self(this);
	ccPicker = ui::showLanguagePicker(this, static_cast<QWidget *>(obs_frontend_get_main_window()), ccPickerSetup(),
					  [self](const QString &code) {
						  if (self)
							  self->saveCcChoice(cc_set(self->ccChoice(), code));
					  });
	focus_back_on_close(ccPicker, streamLangBox);
}

ui::LanguagePickerSetup Dock::ccPickerSetup() const
{
	ui::LanguagePickerSetup setup;
	setup.title = tr("Closed captions language");
	setup.pinned << ui::LanguagePickerOption{tr("As spoken"), QString(), QStringLiteral("🌐")};
	for (const auto &[name, code] : translationLanguages) {
		ui::LanguagePickerOption o{name, code, languageFlags.value(code)};
		const CcSupport support = cc_support(code);
		if (support == CcSupport::None) {
			o.disabled = true;
			o.tooltip = tr("Closed captions only carry Latin letters (the 608 standard), so they can't show "
				       "this language. Use On video or the viewer link.");
		} else if (support == CcSupport::Partial) {
			o.tooltip = tr("Closed captions drop some of this language's letters. On video and the viewer "
				       "link show them all.");
		}
		setup.languages << o;
	}
	const CcChoice c = ccChoice();
	setup.current = c.off() ? QString::fromLatin1(CC_OFF) : c.ccDefault;
	return setup;
}

// The viewer link's picker: every language, as many as wanted, ticked;
// Done applies them, live too, and closed captions stay as they are.
void Dock::openLinkPicker()
{
	if (translationLanguages.isEmpty())
		loadLists();
	QPointer<Dock> self(this);
	linkPicker = ui::showMultiLanguagePicker(this, static_cast<QWidget *>(obs_frontend_get_main_window()),
						 linkPickerSetup(), [self](const QStringList &codes) {
							 if (self)
								 self->saveCcChoice(link_set(self->ccChoice(), codes), true);
						 });
	focus_back_on_close(linkPicker, linkBox);
}

ui::LanguagePickerSetup Dock::linkPickerSetup() const
{
	ui::LanguagePickerSetup setup;
	setup.title = tr("Languages on the viewer link");
	setup.multi = true;
	for (const auto &[name, code] : translationLanguages)
		setup.languages << ui::LanguagePickerOption{name, code, languageFlags.value(code)};
	setup.chosen = ccChoice().extras;
	return setup;
}

// Closed captions' language or the viewer link's saved and sent. The
// viewer link's own languages (`forLink`) turn its row on too, when any are
// chosen: this stream's link, with no broadcast chosen. Closed captions'
// never do: each row is turned on by itself.
void Dock::saveCcChoice(const CcChoice &c, bool forLink)
{
	settings.streamCaptions = !c.none();
	settings.streamCaptionDefault = c.ccDefault;
	settings.streamCaptionLanguages = cc_languages(c);
	settings.linkLanguages = c.extras;
	// Its languages all taken off in its own picker: this stream's link is
	// off, until its row is turned on again.
	if (forLink && c.extras.isEmpty())
		settings.playerLink = false;
	applyCcLanguages();
	if (forLink)
		applyLinkPick(link_pick_from(LinkSettings{settings.playerLink, settings.broadcastId}),
			      linkWanted(captionPlan()));
}

// The viewer link's switch, flicked. Off: no link at Start (its languages
// stay chosen for when it is turned on again). On: this stream's link, made
// at Start or now while live, when languages are chosen for it; with none
// its languages are picked first, and picking them turns it on. A chosen
// broadcast's link is there while the broadcast is chosen. Nothing but
// this, its languages' picker and the BROADCAST list turns the row on or
// off.
void Dock::setViewerLink(bool on)
{
	if (!settings.broadcastId.isEmpty()) {
		showStreamLink();
		return;
	}
	if (!on) {
		settings.playerLink = false;
		settings.save();
		showStreamLink();
		return;
	}
	if (linkWanted(captionPlan())) {
		applyLinkPick(LinkPick{}, true);
	} else {
		showStreamLink(); // off still, until languages are picked
		openLinkPicker();
	}
}

// How viewers get the languages on a link: `pick` (the link the BROADCAST
// panel means: its chosen broadcast's, or this stream's own) saved when
// anything goes on one (`onLink`), and this stream's link made now when
// live.
void Dock::applyLinkPick(const LinkPick &pick, bool onLink)
{
	const LinkSettings now{settings.playerLink, settings.broadcastId};
	const LinkSettings next = apply_link_pick(now, onLink, pick);
	const bool idle = session->state() == Session::State::Idle;
	if (next.playerLink != now.playerLink) {
		settings.playerLink = next.playerLink;
		settings.save();
	}
	// The broadcast as the BROADCAST list chooses it, live too (the
	// transcription moves to it, or leaves it for this stream's link).
	if (next.broadcastId != now.broadcastId)
		chooseBroadcast(next.broadcastId);
	if (settings.playerLink && onLink && !idle && broadcastUrl().isEmpty() && !settings.transcriptionId.isEmpty() &&
	    linkUrl.isEmpty())
		makeStreamLink(settings.transcriptionId);
	else
		showStreamLink();
}

// Closed captions' switch and its Translate as chosen: on unless the
// Default CC is none, and Off (as spoken) or the language they carry.
void Dock::showCcChoice()
{
	const QSignalBlocker quiet(streamLangBox);
	const CcChoice choice = ccChoice();
	const QString current = choice.off() ? QString::fromLatin1(CC_OFF) : choice.ccDefault;
	streamLangBox->setCurrentIndex(qMax(0, streamLangBox->findData(current)));
	{
		// Set here, not by the person: no toggled() for it.
		const QSignalBlocker still(ccSwitch);
		ccSwitch->setChecked(!choice.off());
	}
	ccBox->setVisible(!choice.off());
	ui::LanguageChip::Sentence s;
	s.hug = true;
	s.badge = false;
	s.lead = tr("Translate");
	if (choice.off() || choice.ccDefault.isEmpty()) {
		s.name = tr("Off");
	} else {
		s.flag = languageFlags.value(choice.ccDefault);
		s.name = languageName(choice.ccDefault);
	}
	streamLangBox->setSentence(s);
	streamLangBox->setAccessibleName(tr("Translate: %1").arg(s.name));
	streamLangBox->setAccessibleDescription(tr("Closed captions"));
}

// Closed captions' switch, flicked: off, with their language kept (saved)
// for when they are turned on again; on, in that language, or as spoken
// where none was kept. The viewer link's languages stay as they are.
void Dock::setClosedCaptions(bool on)
{
	const CcChoice c = ccChoice();
	if (on == !c.off())
		return;
	if (!on) {
		settings.streamCaptionWas = c.ccDefault;
		saveCcChoice(cc_set(c, QString::fromLatin1(CC_OFF)));
		return;
	}
	CcChoice next = cc_set(c, settings.streamCaptionWas);
	if (next.off())
		next = cc_set(c, QString());
	saveCcChoice(next);
}

// The CC languages changed (or the spoken one, for As spoken): saved, CC
// sent in the Default CC, and the notes, offer and card follow.
void Dock::applyCcLanguages()
{
	const CaptionPlan plan = captionPlan();
	if (settings.streamCaptions)
		// For earlier versions, which read this one alone.
		settings.streamCaptionLanguage = plan.cc ? plan.ccLanguage : settings.streamCaptionLanguages.value(0);
	settings.save();
	streamCaptions->configure(plan.cc, plan.ccLanguage);
	showCcChoice();
	showStreamLink();
	showViewersSee();
	showPreviewToggle(); // it names the spoken language
}

// The streaming service OBS is set up for (Settings → Stream), by its name
// or its server's address. Only once OBS has loaded it (Dock::obsLoaded):
// asked for one while it loads its plugins, OBS makes a default one.
static StreamService obs_stream_service()
{
	obs_service_t *service = obs_frontend_get_streaming_service();
	obs_data_t *set = service ? obs_service_get_settings(service) : nullptr;
	if (!set)
		return StreamService::Other;
	const StreamService found = stream_service(QString::fromUtf8(obs_data_get_string(set, "service")),
						   QString::fromUtf8(obs_data_get_string(set, "server")));
	obs_data_release(set);
	return found;
}

// Closed captions' one line (src/caption-plan.hpp cc_note): only what
// needs doing. What's wrong, in the warning colour: a language they can't
// show, letters dropped. Else, where OBS streams to YouTube, its own
// setting, without which nothing shows there. How viewers turn them on is
// said on the row's name, on hover, with that nothing is sent until OBS
// streams.
void Dock::showCcNote()
{
	QString text;
	const char *level = "";
	const CcChoice choice = ccChoice();
	const CaptionPlan plan = captionPlan();
	// What the note names: the language that can't be shown, those that
	// lose letters, and whether a viewer link is offered for them.
	CcNote note = cc_note(choice, plan, streamCaptions->dropping(), obs_frontend_streaming_active());
	// On Auto detect, As spoken: a language heard that they can't show.
	// Said here only: they stay set as chosen, each caption they can't
	// show left out by the sender itself.
	const Session::State state = session->state();
	const QString heardCant = cc_heard_cant_show(choice, settings.spokenLanguage, heard.shown(),
						     state == Session::State::Live || state == Session::State::Starting);
	if (!heardCant.isEmpty())
		note = CcNote::CantShow;
	const bool unsent = note == CcNote::NotStreaming;
	// The service is read only for the notes that name it (closed captions
	// on, nothing wrong with them), once OBS has loaded it and never while
	// OBS closes: asked for its service when it has none, OBS makes one.
	const bool named = unsent || note == CcNote::HowViewers;
	const StreamService service = named && obsLoaded && !shuttingDown ? obs_stream_service() : StreamService::Other;
	if (named)
		note = cc_how(service);
	// The language closed captions can't show: with As spoken the one
	// spoken (set, or heard on Auto detect).
	const QString cantShow = languageName(!heardCant.isEmpty()	  ? heardCant
					      : plan.cantShow.isEmpty() ? choice.ccDefault
									: plan.cantShow.first());
	QStringList dropped;
	// A viewer link shows every letter: offered until the link is on with
	// the language on it.
	const bool linkOn = !settings.broadcastId.isEmpty() || settings.playerLink;
	bool offerLink = !linkOn;
	for (const QString &code : plan.dropsLetters) {
		dropped << languageName(code);
		offerLink = offerLink || !choice.extras.contains(code);
	}
	switch (note) {
	case CcNote::CantShow:
		text = tr("Closed captions can't show %1. Use On video or the viewer link.")
			       .arg(cantShow.toHtmlEscaped());
		level = "warn";
		break;
	case CcNote::Dropping:
		text = tr("Closed captions are dropping letters.");
		level = "warn";
		break;
	case CcNote::DropsLetters:
		text = tr("Closed captions drop some %1 letters.")
			       .arg(dropped.join(QStringLiteral(", ")).toHtmlEscaped());
		if (offerLink)
			text += QStringLiteral(" <a href=\"link\" style=\"color:%1; text-decoration:none;\">%2</a>")
					.arg(ui::Theme::of(this).brand, tr("Show them all with a viewer link"));
		level = "warn";
		break;
	case CcNote::HowYouTube:
		text = tr("On YouTube, set Closed captions to Embedded 608/708 in your stream settings.");
		break;
	case CcNote::None:
	case CcNote::NotStreaming:
	case CcNote::HowTwitch:
	case CcNote::HowViewers:
		break; // said on the name, on hover
	}
	if (ccNote->text() != text)
		ccNote->setText(text);
	set_level(ccNote, level);
	ccNote->setVisible(!text.isEmpty());
	QString how = service == StreamService::Twitch ? tr("Viewers turn them on with the CC button in the Twitch player.")
						       : tr("Viewers turn them on with the CC button in their player.");
	if (unsent)
		how += QLatin1Char(' ') + tr("Sent only while OBS streams.");
	ccName->setToolTip(how);
}

// The chosen broadcast's link, for viewers; empty when none is chosen
// (or it has none).
QString Dock::broadcastUrl() const
{
	return broadcastObjects.value(settings.broadcastId).value("shareUrl").toString();
}

// Whether languages are chosen for the viewer link: with this stream's link
// asked for, or a broadcast chosen, what its row being on goes by. Closed
// captions' language, the one spoken and the one heard never count.
bool Dock::linkWanted(const CaptionPlan &plan) const
{
	return !plan.extras.isEmpty();
}

// "Show them all with a viewer link", under closed captions that drop some
// of their language's letters: that language chosen for the viewer link
// too, and its row on (this stream's link made now while live, else when
// captions start; a chosen broadcast's is there already).
void Dock::createStreamLink()
{
	const CcChoice c = ccChoice();
	QStringList codes = c.extras;
	for (const QString &code : captionPlan().dropsLetters)
		if (!codes.contains(code))
			codes << code;
	saveCcChoice(link_set(c, codes), true);
}

// The Viewer link row and the link in the hidden live card, as things
// stand. Under the row's Translate, a link only once there is one to show:
// the chosen broadcast's at any time, this stream's own once it is made;
// or, while captions run, that it could not be made.
void Dock::showStreamLink()
{
	using Phase = ui::StreamLinkOffer::Phase;
	const CaptionPlan plan = captionPlan();
	const bool live = session->state() != Session::State::Idle;
	const QString broadcast = broadcastUrl();
	const bool wanted = linkWanted(plan);
	const LinkState state = link_state(wanted, LinkSettings{settings.playerLink, settings.broadcastId});
	ui::StreamLinkOffer::State st;
	// A chosen broadcast's link is there with no language picked for it
	// too: viewers pick any on its page.
	const bool ofBroadcast = state == LinkState::Broadcast || !broadcast.isEmpty();
	const bool made = live && !linkUrl.isEmpty() && linkFor == settings.transcriptionId;
	if (ofBroadcast) {
		st.phase = Phase::Ready;
		st.url = broadcast;
		// Who has it open (while captions run), and its QR code for the
		// scene: the Broadcast Link source shows a broadcast's link only.
		st.viewers = linkViewers;
		st.qr = linkInProgram ? ui::StreamLinkOffer::Qr::InScene : ui::StreamLinkOffer::Qr::Add;
	} else if (state == LinkState::StreamLink && made) {
		st.phase = Phase::Ready;
		st.url = linkUrl;
	} else if (state == LinkState::StreamLink && live && !linkError.isEmpty()) {
		st.phase = Phase::Failed;
		st.error = linkError;
	}
	linkOffer->setState(st);
	// The row's switch: on with a chosen broadcast's link (there while the
	// broadcast is chosen: its switch stays), or this stream's own.
	const bool ofChosen = !settings.broadcastId.isEmpty();
	const bool on = ofChosen || state == LinkState::StreamLink;
	{
		// Set here, not by the person: no toggled() for it.
		const QSignalBlocker quiet(linkSwitch);
		linkSwitch->setChecked(on);
	}
	linkSwitch->setEnabled(!ofChosen);
	linkSwitch->setToolTip(ofChosen ? tr("Your broadcast's link. To turn it off, choose No broadcast.") : QString());
	linkRowBox->setVisible(on);
	linkOffer->setVisible(on && st.shows());

	// The viewer link's Translate: the languages meant for it, Off with
	// none (a broadcast's link is there all the same).
	const QStringList codes = plan.extras;
	ui::LanguageChip::Sentence pill;
	pill.hug = true;
	pill.badge = false;
	pill.lead = tr("Translate");
	QStringList names;
	for (const QString &code : codes) {
		const QString name = languageName(code);
		pill.several << qMakePair(languageFlags.value(code.isEmpty() ? settings.spokenLanguage : code), name);
		names << name;
	}
	pill.name = names.isEmpty() ? tr("Off") : names.first();
	linkBox->setSentence(pill);
	linkBox->setAccessibleName(tr("Translate: %1").arg(names.isEmpty() ? pill.name : names.join(QStringLiteral(", "))));
	linkBox->setAccessibleDescription(tr("Viewer link"));

	const QString url = broadcast.isEmpty() ? (wanted ? st.url : QString()) : broadcast;
	const bool inCard = live && !url.isEmpty();
	viewersLinkName->setText(inCard ? tr("✓  Viewer link: viewers pick a language") : tr("–  No viewer link"));
	viewersLink->setUrl(inCard ? url : QString());
	viewersLink->setVisible(inCard);
	showCcNote();
}

// The live transcription's link with every language: the one made for it
// before when there is one (a Start that took over), else a new one.
void Dock::makeStreamLink(const QString &id)
{
	if (id.isEmpty() || (linkMaking && linkFor == id)) {
		// Nothing to ask for, or asked already: the row as it stands (its
		// switch may have been flicked on meanwhile).
		showStreamLink();
		return;
	}
	linkMaking = true;
	linkFor = id;
	linkUrl.clear();
	linkError.clear();
	showStreamLink();
	const bool video = settings.sendVideo;
	auto done = [this, id, video](const QJsonObject &link, const QString &error) {
		if (linkFor != id)
			return;
		linkMaking = false;
		linkUrl = share_link_url(link, video);
		linkError = linkUrl.isEmpty() ? (error.isEmpty() ? tr("no link came back") : error) : QString();
		showStreamLink();
	};
	api->get("/v1/transcriptions/" + id + "/share-links",
		 [this, id, done](int, const QJsonDocument &doc, const QString &) {
			 const QJsonObject found = find_player_link(share_links_in(doc));
			 if (!found.isEmpty()) {
				 done(found, QString());
				 return;
			 }
			 api->post("/v1/transcriptions/" + id + "/share-links",
				   QJsonObject{{"label", QString::fromLatin1(PLAYER_LINK_LABEL)}},
				   [done](int, const QJsonDocument &made, const QString &error) {
					   done(error.isEmpty() ? made.object() : QJsonObject(), error);
				   });
		 });
}

void Dock::setTrackOpen(bool open)
{
	trackOpen = open;
	trackRowWidget->setVisible(open);
	changeTrackButton->setText(open ? tr("Done") : tr("Change"));
}

// The track is read while the dock is on screen and signed in.
void Dock::readTrack()
{
	if (!trackReader || shuttingDown)
		return;
	const bool want = isVisible() && !settings.apiKey.isEmpty();
	const int track = want ? settings.audioTrack : 0;
	if (track != trackReader->track())
		trackReader->setTrack(track);
	showMeter();
}

void Dock::showMeter()
{
	if (shuttingDown || !trackReader->track())
		return;
	// The track being read (1 to 6), not the setting, which may be anything.
	const int track = trackReader->track();
	const TrackSources src = TrackSources::of(track);
	const bool flat = trackReader->flat();
	// Under the meter: what is on the track; after 5 s of silence, why.
	QString text;
	if (!flat)
		text = src.names.isEmpty() ? tr("Listening to Track %1").arg(track)
					   : tr("Listening to Track %1: %2").arg(track).arg(src.names.join(QStringLiteral(", ")));
	else if (src.cause == TrackSources::Cause::None)
		text = tr("No sound: nothing is on Track %1.").arg(track);
	else if (src.cause == TrackSources::Cause::Muted)
		text = tr("Track %1: %2 is muted.").arg(track).arg(src.muted.join(QStringLiteral(", ")));
	else
		text = tr("Track %1: %2 is quiet. Speak to test.").arg(track).arg(src.names.join(QStringLiteral(", ")));
	// Nothing on the track: the choice is shown, as that is the fix.
	if (flat && src.cause == TrackSources::Cause::None && !trackOpen)
		setTrackOpen(true);
	auto *line = static_cast<ui::ElidedLabel *>(meterLine);
	if (line->fullText() != text)
		line->setFullText(text);
	line->setToolTip(text);
	set_level(meterLine, flat ? "warn" : "");
	meterLine->setVisible(!text.isEmpty());
	if (!advAudioLooked) {
		// An OBS-internal name: offered only where OBS has it.
		advAudioLooked = true;
		if (auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window()))
			advAudioAction = main->findChild<QAction *>("actionAdvAudioProperties");
	}
	advMenuButton->setVisible(advAudioAction);
	// The live card: words only for a problem.
	const QString live = flat ? text : QString();
	if (liveMeterLine->text() != live)
		liveMeterLine->setText(live);
	set_level(liveMeterLine, "warn");
	liveMeterLine->setVisible(!live.isEmpty());
}

// A sample caption in the spoken language, where we have one.
static QString sample_text(const QString &lang)
{
	static const QHash<QString, QString> samples = {
		{"en", "This is how your captions will look. Drag this box into place."},
		{"de", "So sehen eure Untertitel aus. Zieht diesen Kasten an seinen Platz."},
		{"es", "Así se verán tus subtítulos. Arrastra este cuadro a su sitio."},
		{"fr", "Voici à quoi ressembleront vos sous-titres. Faites glisser ce cadre à sa place."},
		{"it", "Ecco come appariranno i sottotitoli. Trascina questo riquadro al suo posto."},
		{"pt", "É assim que as legendas vão aparecer. Arraste esta caixa para o lugar."},
		{"nl", "Zo zien je ondertitels eruit. Sleep dit vak naar zijn plek."},
		{"pl", "Tak będą wyglądać napisy. Przeciągnij to pole na miejsce."},
		{"sv", "Så här ser dina undertexter ut. Dra rutan dit den ska vara."},
		{"tr", "Altyazılarınız böyle görünecek. Bu kutuyu yerine sürükleyin."},
	};
	return samples.value(lang.section('-', 0, 0).toLower(), samples.value("en"));
}

static bool has_sample(const QString &lang)
{
	return sample_text(lang) != sample_text(QStringLiteral("en")) || lang.section('-', 0, 0).toLower() == "en";
}

// Without a source in the scene there is no box to drag (the preview's
// overlay stays put): the first sentence alone.
static QString sample_text(const QString &lang, bool draggable)
{
	const QString both = sample_text(lang);
	return draggable ? both : both.section(QStringLiteral(". "), 0, 0) + QLatin1Char('.');
}

void Dock::setSample(bool on)
{
	if (!sampleButton)
		return;
	// Anything OBS sends out counts: the stream, a recording, the replay
	// buffer, the virtual camera.
	const bool obsLive = obs_frontend_streaming_active() || obs_frontend_recording_active() ||
			     obs_frontend_replay_buffer_active() || obs_frontend_virtualcam_active();
	if (on) {
		// Labelled as captions will be: none with Detect speakers off.
		const QString who = settings.speakerLabels == QLatin1String("off") ? QString() : tr("Speaker 1");
		const QString words = sample_text(translate.choice.isEmpty() ? settings.spokenLanguage : translate.choice,
						  captionsInProgram || captionsInPreview);
		// Live in OBS, the scene's sources would put it in the stream: the
		// preview only then.
		SceneHub::instance()->setSample(who, obsLive ? QString() : words);
		// On the preview too when the scene can't show it (live, or no
		// source), or when My preview is on; else (a source just added) not.
		if (overlay) {
			if (obsLive || previewCaptionsShown() || !captionsInProgram)
				overlay->setCaption(who, words);
			else
				overlay->setCaption(QString(), QString());
		}
		if (!sampleOn)
			sampleTimer->start();
	} else {
		SceneHub::instance()->setSample(QString(), QString());
		if (overlay && sampleOn)
			overlay->setCaption(QString(), QString());
		sampleTimer->stop();
	}
	sampleOn = on;
	sampleButton->setChecked(on);
	fitOnVideo(); // Sample, or Hide sample
}

// The links at the right end of On video's options: Style, and before
// captions run Sample (Hide sample while one shows; Hide where the line is
// too short for that beside Style and the chip's own words). The two are
// counted as taking the same room whichever show and whatever they say, so
// the line is one or two lines at a width, never by what it holds.
void Dock::fitOnVideo()
{
	if (!onVideoOptions)
		return;
	const bool idle = session->state() == Session::State::Idle;
	// What the link asks for with each of its words, by the width alone:
	// never by the words it has now (Hide sample and Hide could each ask
	// for the other, at one width, without end).
	const int chrome = ui::chromeWidth(sampleButton);
	auto asks = [&](const QString &words) { return ui::wordsWidth(sampleButton, words) + chrome; };
	const int gap = 6;
	const int reserved = styleButton->sizeHint().width() + gap + asks(tr("Sample"));
	onVideoOptions->setEndRoom(reserved);
	const QString sample = sampleOn ? tr("Hide sample") : tr("Sample");
	const QString brief = sampleOn ? tr("Hide") : sample;
	const int line = onVideoOptions->width();
	const int chip = translateBox->sizeHint().width();
	const bool two = translateBox->minimumSizeHint().width() + 8 + reserved > line;
	const int room = two ? line : line - 8 - chip;
	const QString words = styleButton->sizeHint().width() + gap + asks(sample) <= room ? sample : brief;
	if (sampleButton->text() != words)
		sampleButton->setText(words);
	sampleButton->setToolTip(sampleOn ? tr("Hide the sample caption")
					  : tr("Show a sample caption for a minute, to place the box"));
	sampleButton->setVisible(idle);
}

void Dock::toggle()
{
	if (settings.apiKey.isEmpty())
		return;
	if (session->state() != Session::State::Idle)
		session->stop();
	else if (!startPanel->isBlocked())
		// An unsupported version does not start: Start is disabled, and
		// the hotkey does no more than the button.
		startSession(true);
}

void Dock::startCaptions()
{
	if (!settings.apiKey.isEmpty() && !startPanel->isBlocked() && session->state() == Session::State::Idle)
		startSession(true);
}

void Dock::stopCaptions()
{
	if (session->state() != Session::State::Idle)
		session->stop();
}

void Dock::bringToFront()
{
	auto *dw = qobject_cast<QDockWidget *>(parentWidget());
	if (!dw)
		return;
	dw->show();
	dw->raise(); // over the docks tabbed with it
	if (dw->isFloating())
		dw->activateWindow();
}

static bool obs_busy()
{
	return obs_frontend_streaming_active() || obs_frontend_recording_active();
}

void Dock::obsOutputStarted()
{
	if (startview::follows(settings.followObs, settings.startedByHand) && !settings.apiKey.isEmpty() &&
	    session->state() == Session::State::Idle)
		startSession(false);
	updateFollowHint();
	obsActivityChanged();
	showCcNote(); // closed captions go out with the stream only
}

void Dock::obsOutputStopped()
{
	if (startview::follows(settings.followObs, settings.startedByHand) && !obs_busy())
		session->stop();
	updateFollowHint();
	obsActivityChanged();
	showCcNote();
}

void Dock::updateFollowHint()
{
	startPanel->setFollowOffered(settings.startedByHand);
	startPanel->setFollow(startview::follows(settings.followObs, settings.startedByHand));
	startPanel->setObsBusy(obs_busy());
}

// The transcript buttons once there is a transcript; Edit or + New.
void Dock::updateLinks()
{
	const bool idle = session->state() == Session::State::Idle;
	transcriptBlock->setVisible(!settings.transcriptionId.isEmpty() &&
				    (!idle || justEnded == settings.transcriptionId));
	transcriptHead->setVisible(idle);
	youtubeButton->setVisible(idle);
	transcriptEyebrow->setText(lastDurationS >= 0 ? tr("Last transcript · %1").arg(duration_text(lastDurationS))
						      : tr("Last transcript"));
	const bool chosen = broadcastObjects.contains(settings.broadcastId);
	// A round icon button, as tall as the list beside it: a pencil, or a
	// plus while there is no broadcast to edit.
	{
		const ui::Theme t = ui::Theme::of(this);
		const QStringList rgb = t.fgRgb.split(',');
		QColor ink(rgb.value(0).toInt(), rgb.value(1).toInt(), rgb.value(2).toInt(), 210);
		editBroadcastButton->setText(QString());
		editBroadcastButton->setIcon(
			ui::lineIcon(chosen ? "edit" : "add", ink, 18, editBroadcastButton->devicePixelRatioF()));
		editBroadcastButton->setIconSize(QSize(18, 18));
		editBroadcastButton->setAccessibleName(chosen ? tr("Edit broadcast") : tr("New broadcast"));
	}
	editBroadcastButton->setToolTip(chosen ? tr("Edit this broadcast: name, link, visibility, language, speakers")
					       : tr("Make a broadcast: a link viewers open"));
	copyBroadcastButton->setEnabled(chosen);
}

void Dock::openTranscription()
{
	if (!settings.transcriptionId.isEmpty())
		QDesktopServices::openUrl(QUrl(api->appBase() + "/transcriptions/" + settings.transcriptionId));
}

void Dock::copyBroadcastLink()
{
	const QString url = broadcastObjects.value(settings.broadcastId).value("shareUrl").toString();
	if (url.isEmpty())
		return;
	QGuiApplication::clipboard()->setText(url);
	ui::flash(copyBroadcastButton, tr("✓ Copied"));
}

// A link to read the transcript at, made once per click (each is its own
// link, revocable in VocalStack).
void Dock::copyTranscriptLink()
{
	if (settings.transcriptionId.isEmpty())
		return;
	copyLinkButton->setEnabled(false);
	QJsonObject body{{"label", tr("OBS")}};
	api->post("/v1/transcriptions/" + settings.transcriptionId + "/share-links", body,
		  [this](int, const QJsonDocument &doc, const QString &error) {
			  copyLinkButton->setEnabled(true);
			  const QString url = doc.object().value("url").toString();
			  if (!error.isEmpty() || url.isEmpty()) {
				  onStatus(tr("Couldn't make a transcript link: %1")
						   .arg(error.isEmpty() ? tr("no link came back") : error),
					   Session::Level::Error);
				  return;
			  }
			  QGuiApplication::clipboard()->setText(url);
			  ui::flash(copyLinkButton, tr("✓ Link copied"));
		  });
}

// The title, summary and chapters of the last transcription, as a video
// description wants them.
void Dock::copyForYouTube()
{
	const QString id = settings.transcriptionId;
	if (id.isEmpty())
		return;
	youtubeButton->setEnabled(false);
	api->get("/v1/transcriptions/" + id + "/summary", [this, id](int, const QJsonDocument &sdoc, const QString &) {
		const QJsonObject summary = sdoc.object();
		const bool ready = summary.value("state").toString() == "ready";
		api->get("/v1/transcriptions/" + id + "/transcript",
			 [this, summary, ready](int, const QJsonDocument &doc, const QString &error) {
				 youtubeButton->setEnabled(true);
				 if (!error.isEmpty()) {
					 onStatus(tr("Couldn't read the transcript: %1").arg(error), Session::Level::Error);
					 return;
				 }
				 const QString text = youtube_text(ready ? summary.value("title").toString() : QString(),
								   ready ? summary.value("summary").toString() : QString(),
								   transcript_cues(doc.object(), QString()));
				 if (text.isEmpty()) {
					 ui::flash(youtubeButton, tr("Nothing to copy yet"), 2500);
					 return;
				 }
				 QGuiApplication::clipboard()->setText(text);
				 const QString state = summary.value("state").toString();
				 ui::flash(youtubeButton,
					   state == "pending" ? tr("✓ Copied · summary not ready yet") : tr("✓ Copied"), 2500);
			 });
	});
}

// "As spoken" / "None", then every language VocalStack translates into;
// the saved choice stays in the list while it is not loaded.
void Dock::fillLanguageBoxes()
{
	auto fill = [this](QComboBox *box, const QString &first, const QString &current) {
		const QSignalBlocker quiet(box);
		box->clear();
		box->addItem(first, QString());
		for (const auto &[name, code] : translationLanguages)
			box->addItem(name, code);
		if (!current.isEmpty() && box->findData(current) < 0)
			box->addItem(current, current);
		box->setCurrentIndex(qMax(0, box->findData(current)));
	};
	{
		// Off, As spoken, what CC can show; then, under a heading, what
		// only a link can.
		const QSignalBlocker quiet(streamLangBox);
		auto *model = qobject_cast<QStandardItemModel *>(streamLangBox->model());
		fill_cc_languages(model, translationLanguages, tr("Off"), tr("As spoken"), tr("Not in closed captions"));
		// Chosen languages not in the list (not loaded yet) stay.
		for (const QString &lang : settings.streamCaptionLanguages)
			if (!lang.isEmpty() && streamLangBox->findData(lang) < 0) {
				streamLangBox->addItem(lang, lang);
				streamLangBox->setItemData(streamLangBox->count() - 1, false, ui::CheckedRole);
			}
		ui::setLanguageFlags(streamLangBox, languageFlags, {{QString(), QStringLiteral("🌐")}});
		streamLangBox->setFlags(languageFlags);
		const int off = streamLangBox->findData(QString::fromLatin1(CC_OFF));
		if (off >= 0)
			streamLangBox->setItemData(off, tr("Off"), ui::LanguageChip::TextRole);
	}
	applyCcLanguages();
	fill(subtitleLangBox, tr("None"), settings.subtitleLanguage);
	ui::setLanguageFlags(subtitleLangBox, languageFlags);
	fillTranslateBox();
}

void Dock::fillAudioTracks()
{
	const QSignalBlocker quiet(audioTrackBox);
	audioTrackBox->clear();
	config_t *profile = obs_frontend_get_profile_config();
	for (int i = 1; i <= MAX_AUDIO_MIXES; i++) {
		const QString key = QStringLiteral("Track%1Name").arg(i);
		const char *name = profile ? config_get_string(profile, "AdvOut", key.toUtf8().constData()) : nullptr;
		const QString n = QString::fromUtf8(name ? name : "").trimmed();
		audioTrackBox->addItem(n.isEmpty() ? tr("Track %1").arg(i) : tr("Track %1 · %2").arg(i).arg(n), i);
	}
	audioTrackBox->setCurrentIndex(qMax(0, audioTrackBox->findData(settings.audioTrack)));
}

// ---------------------------------------------------------------- updates

// The update notice: a newer release, how old this one is, and where the
// install stands. With automatic updates on, a newer release is installed
// as soon as no captions run.
void Dock::showUpdate()
{
	const Updater::Age age = updater->age();
	const Updater::Step step = updater->step();
	const QString latest = updater->latest();
	// Installed, and OBS can start again by itself: Restart OBS, or what to
	// stop first.
	const bool restartable = step == Updater::Step::Installed && Updater::canRestart();
	const QString blocker = restartable ? restartBlocker() : QString();
	const QString restartText = restartWanted ? tr("Restarting…") : tr("Restart OBS");
	// Settings → About follows the update as it goes: the check's answer,
	// the download and install with a spinner, then a check mark.
	{
		const bool working = step == Updater::Step::Downloading || step == Updater::Step::Installing;
		const bool installed = step == Updater::Step::Installed || step == Updater::Step::OnExit;
		const bool waiting = age != Updater::Age::Current && step == Updater::Step::Idle;
		QString about;
		if (step == Updater::Step::Checking && checkWanted)
			about = tr("Checking…");
		else if (working)
			about = QStringLiteral("%1  %2").arg(ui::SPINNER.at(updateSpinFrame % ui::SPINNER.size()),
							     step == Updater::Step::Downloading ? tr("Downloading %1…").arg(latest)
												: tr("Installing %1…").arg(latest));
		else if (installed)
			about = step == Updater::Step::OnExit ? tr("✓ %1 is ready: quit OBS to finish installing it.").arg(latest)
				: !blocker.isEmpty()      ? tr("✓ %1 is installed. %2").arg(latest, blocker)
							      : tr("✓ %1 is installed. Restart OBS to use it.").arg(latest);
		else if (waiting && updater->problem())
			about = updater->message();
		else if (waiting && (updateWanted || settings.autoUpdate) && session->state() != Session::State::Idle)
			about = tr("%1 installs once you stop captions.").arg(latest);
		else if (waiting)
			about = tr("Version %1 is out.").arg(latest);
		else if (checkWanted && !updater->checkError().isEmpty())
			about = tr("Could not check: %1").arg(updater->checkError());
		else if (checkWanted)
			about = tr("You have the latest version.");
		else
			about = checkUpdatesResult->text() == tr("You have the latest version.") ? checkUpdatesResult->text() : QString();
		if (step != Updater::Step::Checking)
			checkWanted = false;
		checkUpdatesResult->setText(about);
		set_level(checkUpdatesResult, waiting && updater->problem() ? "warn" : "");
		checkUpdatesButton->setForms(restartable ? QStringList{restartText}
					     : waiting && !updater->problem()
						     ? QStringList{tr("Update now")}
						     : QStringList{tr("Check for updates"), tr("Check updates")});
		checkUpdatesButton->setEnabled(restartable ? blocker.isEmpty() && !restartWanted
							   : !working && step != Updater::Step::Checking && !installed);
	}
	QString text = updater->message().toHtmlEscaped();
	bool problem = updater->problem();
	// A failed install: the page to download it from by hand.
	if (problem && !text.isEmpty())
		text += " " + anchor(this, PLUGIN_PAGE, tr("Download"));
	const bool pending = age != Updater::Age::Current && step == Updater::Step::Idle;
	if (pending && (settings.autoUpdate || updateWanted) && !settings.apiKey.isEmpty() && !problem &&
	    session->state() == Session::State::Idle) {
		updater->install(); // says how it goes through changed()
		return;
	}
	if (pending && updateWanted && text.isEmpty())
		text = tr("VocalStack for OBS %1 installs once you stop captions.").arg(latest);
	if (text.isEmpty() && pending) {
		switch (age) {
		case Updater::Age::Available:
			text = tr("VocalStack for OBS %1 is out (you have %2).").arg(latest, PLUGIN_VERSION);
			break;
		case Updater::Age::Deprecated:
			text = tr("VocalStack for OBS %1 is out; this version (%2) is old and misses newer features.")
				       .arg(latest, PLUGIN_VERSION);
			problem = true;
			break;
		case Updater::Age::Unsupported:
			text = tr("VocalStack for OBS %1 is out; this version (%2) is no longer supported.")
				       .arg(latest, PLUGIN_VERSION);
			problem = true;
			break;
		case Updater::Age::Current:
			break;
		}
	}
	// Working: a spinner before the words. Done: a check.
	const bool working = step == Updater::Step::Downloading || step == Updater::Step::Installing;
	const bool done = step == Updater::Step::Installed || step == Updater::Step::OnExit;
	if (working != updateSpin->isActive())
		working ? updateSpin->start() : updateSpin->stop();
	updateNoticeText = text;
	const bool dismissed = !text.isEmpty() && text == updateDismissed && !working;
	QString shown = text;
	if (!blocker.isEmpty())
		shown = tr("VocalStack for OBS %1 is installed. %2").arg(latest, blocker).toHtmlEscaped();
	if (working)
		shown = QStringLiteral("%1&nbsp;&nbsp;%2").arg(ui::SPINNER.at(updateSpinFrame % ui::SPINNER.size()), text);
	else if (done)
		shown = QStringLiteral("<span style='color:%1; font-weight:600;'>✓</span>&nbsp;&nbsp;%2")
				.arg(ui::Theme::of(this).ok, shown);
	updateCallout->setTone(problem ? "warn" : "info");
	updateCallout->setText(shown);
	updateCallout->setDismissible(!working);
	updateCallout->setVisible(!text.isEmpty() && !dismissed);
	updateButton->setVisible(pending && !settings.autoUpdate && !updateWanted);
	restartButton->setVisible(restartable);
	restartButton->setText(restartText);
	restartButton->setEnabled(blocker.isEmpty() && !restartWanted);
	// An unsupported version does not start, and says why where Start is.
	const bool blocked = age == Updater::Age::Unsupported && step != Updater::Step::Installed;
	const bool idle = session->state() == Session::State::Idle;
	startPanel->setBlocked(blocked, tr("This version is no longer supported: update to keep captioning"));
	if (blocked && idle) {
		idleStatus->setText(tr("Update to keep captioning: this version is no longer supported. %1")
					    .arg(anchor(this, "update", tr("Update now"))));
		set_level(idleStatus, "error");
		idleStatus->show();
	}
}

QString Dock::restartBlocker() const
{
	QStringList busy;
	if (session->state() != Session::State::Idle)
		busy << tr("captions");
	if (obs_frontend_streaming_active())
		busy << tr("streaming");
	if (obs_frontend_recording_active())
		busy << tr("recording");
	if (obs_frontend_replay_buffer_active())
		busy << tr("the replay buffer");
	if (obs_frontend_virtualcam_active())
		busy << tr("the virtual camera");
	if (busy.isEmpty())
		return {};
	const QString last = busy.takeLast();
	return tr("Stop %1 to restart OBS.").arg(busy.isEmpty() ? last : tr("%1 and %2").arg(busy.join(", "), last));
}

// OBS closes as from its own Quit, so it saves and asks what it would ask.
// The new OBS is started from shutdown(), which runs only once OBS is
// really quitting: a cancelled quit starts nothing.
void Dock::restartObs()
{
	if (restartWanted || updater->step() != Updater::Step::Installed || !Updater::canRestart())
		return;
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!main || !restartBlocker().isEmpty()) {
		showUpdate(); // says what to stop first
		return;
	}
	restartWanted = true;
	restartLapse->start();
	showUpdate();
	QMetaObject::invokeMethod(main, "close", Qt::QueuedConnection);
}

void Dock::obsGoingLive()
{
	if (sampleOn)
		setSample(false);
}

void Dock::obsActivityChanged()
{
	if (updater->step() == Updater::Step::Installed)
		showUpdate();
}

// ---------------------------------------------------------------- sign-in

void Dock::showSignedIn(bool in)
{
	showSignedIn(in, false);
}

void Dock::showSignedIn(bool in, bool stay)
{
	if (!stay)
		pages->setCurrentIndex(in ? Main : SignedOut);
	showWorkspace();
	showEndNotice();
	// Signed out, or another workspace: its credit is not this one's.
	showCredit();
	scheduleCredit();
	readTrack();
	if (!in) {
		support->setActive(false);
		return;
	}
	const QString who = settings.account.isEmpty() ? tr("an API key") : settings.account;
	// An address may wrap after its @ and its dots (a zero-width space), so
	// a long one is never cut in a narrow dock.
	QString shown = who.toHtmlEscaped();
	shown.replace(QLatin1Char('@'), QStringLiteral("@&#8203;")).replace(QLatin1Char('.'), QStringLiteral(".&#8203;"));
	settingsAccount->setText(tr("Signed in as <b>%1</b>").arg(shown));
	refreshWorkspace();
	refreshPlan();
	support->setActive(true);
	loadLists();
	loadBroadcasts();
	metadataPanel->reload();
	session->refreshLimits();
	updateLinks();
	// When signed in (nothing is sent before): whether a newer release is
	// out, now and every 8 hours.
	updater->check();
}

void Dock::signedIn(const QString &key, const QString &account, const Workspace &workspace, bool viaConnect)
{
	takeKey(key, account, workspace, viaConnect);
	signInStatus->clear();
	enterWorkspace(true);
}

// ---------------------------------------------------------------- workspace

void Dock::setWorkspace(const Workspace &w)
{
	if (w != settings.workspace) {
		settings.workspace = w;
		settings.save();
	}
	// The link is signed again every month; the icon is another one only
	// when its version is.
	const QString want = w.iconVersion();
	if (want != settings.workspaceIconVersion && (!workspaceIcon.isNull() || !settings.workspaceIconVersion.isEmpty())) {
		workspaceIcon = QImage();
		settings.workspaceIconVersion.clear();
		settings.save();
		Settings::saveWorkspaceIcon(w.id, QByteArray());
	}
	if (want.isEmpty()) {
		workspaceIconWanted.clear();
	} else if (workspaceIcon.isNull() && workspaceIconWanted != want) {
		workspaceIconWanted = want;
		const QString id = w.id;
		api->fetch(w.iconUrl, [this, want, id](const QByteArray &png) {
			if (workspaceIconWanted != want)
				return;
			workspaceIconWanted.clear();
			QImage image;
			// Not fetched or not a picture (or another workspace in use
			// by now): the initials stay, and the next check asks again.
			if (png.isEmpty() || !image.loadFromData(png) || settings.workspace.id != id ||
			    settings.workspace.iconVersion() != want)
				return;
			workspaceIcon = image;
			settings.workspaceIconVersion = want;
			settings.save();
			Settings::saveWorkspaceIcon(id, png);
			showWorkspace();
		});
	}
	showWorkspace();
}

void Dock::refreshWorkspace()
{
	const QString key = settings.apiKey;
	if (key.isEmpty())
		return;
	api->get("/v1/me", [this, key](int, const QJsonDocument &doc, const QString &error) {
		if (!error.isEmpty() || key != settings.apiKey)
			return;
		// An older VocalStack names no workspace: what is shown stays.
		const Workspace w = Workspace::fromJson(doc.object().value("workspace"));
		if (w.known())
			setWorkspace(w);
		followLastLanguage(doc.object().value("lastLanguage"), false, false);
	});
}

// After our transcription ends: /v1/me again once VocalStack has finalized
// it (10 s), and once more in case that was early (60 s).
void Dock::lookAfterEnd(bool lastTry)
{
	const QString key = settings.apiKey;
	if (key.isEmpty())
		return;
	api->get("/v1/me", [this, key, lastTry](int, const QJsonDocument &doc, const QString &error) {
		if (!error.isEmpty() || key != settings.apiKey)
			return;
		followLastLanguage(doc.object().value("lastLanguage"), true, lastTry);
	});
}

// The spoken language follows the last finished transcription from OBS
// (lastLanguage; missing or null before the server has it: nothing).
void Dock::followLastLanguage(const QJsonValue &value, bool afterEnd, bool lastTry)
{
	if (!value.isString())
		return;
	if (spokenLanguages.isEmpty()) {
		// Checked against the list once it is here.
		lastLanguagePending = true;
		pendingLastLanguage = value;
		pendingAfterEnd = afterEnd;
		pendingLastTry = lastTry;
		return;
	}
	const QString code = lastLanguage.apply(
		value,
		[this](const QString &c) {
			for (const auto &l : spokenLanguages)
				if (l.second == c)
					return true;
			return false;
		},
		afterEnd, lastTry);
	if (settings.lastLanguageSeen != lastLanguage.seen) {
		settings.lastLanguageSeen = lastLanguage.seen;
		settings.save();
	}
	if (!code.isEmpty() && code != settings.spokenLanguage) {
		obs_log(LOG_INFO, "spoken language: %s, the last one transcribed", code.toUtf8().constData());
		chooseSpoken(code, false);
	}
}

QString Dock::workspaceLabel(const Workspace &w) const
{
	return w.personal ? tr("Personal workspace") : w.name;
}

// The header's workspace, the gear, and the note under the header. Until
// VocalStack has named the workspace the header shows none (Settings says
// who is signed in).
void Dock::showWorkspace()
{
	const Workspace &w = settings.workspace;
	const bool in = !settings.apiKey.isEmpty();
	workspaceButton->setWorkspace(w, workspaceIcon, workspaceLabel(w));
	workspaceButton->setVisible(in && w.known());
	workspaceButton->setBusy(changingWorkspace || !switchingTo.isEmpty());
	settingsGear->setVisible(in);
	if (changingWorkspace) {
		workspaceStatus->setTone("info");
		workspaceStatus->setText(tr("Choose a workspace in your browser…").toHtmlEscaped() + QStringLiteral(" &nbsp;") +
					 anchor(this, "cancel", tr("Cancel")));
		workspaceStatus->setDismissible(false);
	} else if (!workspaceError.isEmpty() && workspaceErrorOffersAdd) {
		workspaceStatus->setTone("error");
		workspaceStatus->setText(workspaceError.toHtmlEscaped() + QStringLiteral(" &nbsp;") +
					 anchor(this, "add", tr("Add workspace…")));
		workspaceStatus->setDismissible(true);
	} else if (!workspaceError.isEmpty()) {
		workspaceStatus->setTone("error");
		workspaceStatus->setBalancedText(QString(), workspaceError);
		workspaceStatus->setDismissible(true);
	}
	workspaceStatusBox->setVisible(in && (changingWorkspace || !workspaceError.isEmpty()));
}

// Opens under the pill, as the iPhone app's Workspace section: the
// workspace in use as a card (its mark, name, plan and who is signed in,
// and a note when switching cannot happen now), every workspace this OBS
// has signed in to (a click switches at once, ✕ removes one), then Add
// workspace… (the browser sign-in), Manage workspaces and Sign out.
void Dock::openWorkspaceMenu()
{
	const Workspace &w = settings.workspace;
	const bool idle = session->state() == Session::State::Idle;
	auto *menu = new QMenu(this);
	menu->setAttribute(Qt::WA_DeleteOnClose);
	ui::styleMenu(menu, this);
	const QString planShown = settings.viaConnect ? settings.plan : tr("API KEY");

	const int cardW = 280;
	auto *card = new QWidget;
	card->setFixedWidth(cardW);
	auto *cv = new QVBoxLayout(card);
	cv->setContentsMargins(12, 8, 12, 6);
	cv->setSpacing(8);
	auto *row = new QHBoxLayout;
	row->setSpacing(10);
	auto *mark = new ui::WorkspaceMark(36);
	mark->setWorkspace(w, workspaceIcon);
	row->addWidget(mark, 0, Qt::AlignVCenter);
	auto *texts = new QVBoxLayout;
	texts->setSpacing(1);
	auto *nameRow = new QHBoxLayout;
	nameRow->setSpacing(6);
	auto *name = new ui::ElidedLabel;
	name->setElideMode(Qt::ElideRight);
	name->setTextInteractionFlags(Qt::NoTextInteraction);
	QFont nameFont = name->font();
	nameFont.setWeight(QFont::DemiBold);
	name->setFont(nameFont);
	name->setFullText(workspaceLabel(w));
	nameRow->addWidget(name, 1);
	if (!planShown.isEmpty()) {
		auto *chip = new QLabel(planShown);
		chip->setProperty("role", "chip");
		if (!settings.viaConnect)
			chip->setProperty("tone", "mute");
		// Tall enough for its 8 px corners (Qt draws a radius over half the
		// height square), and never squeezed: the name gives way.
		chip->setFixedHeight(18);
		chip->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
		nameRow->addWidget(chip, 0, Qt::AlignVCenter);
	}
	texts->addLayout(nameRow);
	auto *who = new ui::ElidedLabel;
	who->setProperty("role", "muted");
	who->setElideMode(Qt::ElideRight);
	who->setTextInteractionFlags(Qt::NoTextInteraction);
	who->setFullText(settings.viaConnect && !settings.account.isEmpty() ? tr("Signed in as %1").arg(settings.account)
									    : tr("Signed in with an API key"));
	texts->addWidget(who);
	row->addLayout(texts, 1);
	cv->addLayout(row);
	// Why the others cannot be switched to now, or what is under way.
	QString note;
	const char *level = "";
	if (changingWorkspace) {
		note = tr("Choose a workspace in your browser…");
	} else if (!workspaceError.isEmpty()) {
		note = workspaceError;
		level = "error";
	} else if (!idle) {
		note = tr("Stop captions to switch the workspace.");
		level = "warn";
	}
	if (!note.isEmpty()) {
		auto *noteLabel = ui::muted(note);
		set_level(noteLabel, level);
		cv->addWidget(noteLabel);
	}
	// As tall as its wrapped note needs at that width.
	card->setFixedHeight(cv->hasHeightForWidth() ? cv->totalHeightForWidth(cardW) : cv->totalSizeHint().height());
	auto *head = new QWidgetAction(menu);
	head->setDefaultWidget(card);
	menu->addAction(head);
	menu->addSeparator();

	// Every saved workspace, the one in use ticked.
	const QList<SavedWorkspace> saved = saved_list(settings);
	for (const SavedWorkspace &sw : saved) {
		const bool current = sw.workspace.id == w.id;
		QImage icon = current ? workspaceIcon : QImage();
		if (!current && !sw.iconVersion.isEmpty())
			icon.loadFromData(Settings::loadWorkspaceIcon(sw.workspace.id));
		const QString plan = sw.viaConnect ? sw.plan : tr("API KEY");
		auto *line = new ui::WorkspaceRow(sw.workspace, icon, workspaceLabel(sw.workspace), current ? QString() : plan,
						  current);
		line->setFixedWidth(cardW);
		line->setSwitchable(current || (idle && !changingWorkspace && switchingTo.isEmpty()));
		const QString id = sw.workspace.id;
		connect(line, &QAbstractButton::clicked, menu, [this, menu, id, current, idle]() {
			if (!current && (!idle || changingWorkspace || !switchingTo.isEmpty()))
				return;
			menu->close();
			if (!current)
				switchWorkspace(id);
		});
		connect(line, &ui::WorkspaceRow::forgetRequested, menu, [this, menu, id]() {
			menu->close();
			forgetWorkspace(id);
		});
		auto *action = new QWidgetAction(menu);
		action->setDefaultWidget(line);
		menu->addAction(action);
	}

	QAction *add = menu->addAction(ui::menuIcon("add", this),
				       changingWorkspace ? tr("Cancel adding the workspace") : tr("Add workspace…"));
	add->setEnabled(changingWorkspace || idle);
	if (!add->isEnabled())
		add->setToolTip(tr("Stop captions to switch the workspace."));
	else if (!changingWorkspace)
		add->setToolTip(tr("Sign in to another workspace in your browser"));
	connect(add, &QAction::triggered, this, &Dock::addWorkspace);
	QAction *manage = menu->addAction(ui::menuIcon("open", this), tr("Manage workspaces"));
	manage->setToolTip(tr("Rename, invite people and more, in the dashboard"));
	connect(manage, &QAction::triggered, this,
		[this]() { QDesktopServices::openUrl(QUrl(api->appBase() + "/workspaces")); });
	menu->addSeparator();
	QAction *out = menu->addAction(ui::menuIcon("signout", this), tr("Sign out"));
	out->setEnabled(idle);
	out->setToolTip(!idle		     ? tr("Stop captions to sign out.")
			: saved.size() > 1 ? tr("Sign out of %1; the other workspaces stay").arg(workspaceLabel(w))
					   : tr("Sign out of %1").arg(workspaceLabel(w)));
	connect(out, &QAction::triggered, this, [this]() { signOut(QString()); });

	// At the foot: the VocalStack logo, and which release this is.
	menu->addSeparator();
	{
		auto *foot = new QWidget;
		foot->setFixedWidth(cardW);
		auto *fh = new QHBoxLayout(foot);
		fh->setContentsMargins(12, 6, 12, 8);
		fh->setSpacing(8);
		auto *logo = new QLabel;
		char *path = obs_module_file(ui::Theme::of(this).dark ? "logo-white@2x.png" : "logo@2x.png");
		QPixmap pm(QString::fromUtf8(path));
		bfree(path);
		const qreal dpr = devicePixelRatioF();
		if (!pm.isNull()) {
			// 16 px tall, sharp on any screen.
			pm = pm.scaledToHeight(qRound(16 * dpr), Qt::SmoothTransformation);
			pm.setDevicePixelRatio(dpr);
			logo->setPixmap(pm);
		}
		logo->setToolTip(QStringLiteral("VocalStack"));
		fh->addWidget(logo, 0, Qt::AlignVCenter);
		fh->addStretch(1);
		auto *version = ui::muted(QStringLiteral("v") + QString::fromLatin1(PLUGIN_VERSION));
		fh->addWidget(version, 0, Qt::AlignVCenter);
		auto *action = new QWidgetAction(menu);
		action->setDefaultWidget(foot);
		menu->addAction(action);
	}

	// The plan and the name as VocalStack has them now, for next time.
	refreshWorkspace();
	refreshPlan();
	workspaceButton->setOpen(true);
	connect(menu, &QMenu::aboutToHide, this, [this]() { workspaceButton->setOpen(false); });
	menu->popup(workspaceButton->mapToGlobal(QPoint(0, workspaceButton->height() + 6)));
}

void Dock::toggleSettings()
{
	int page = pages->currentIndex();
	if (page == SettingsPage || page == SupportPage) {
		goBack();
	} else {
		if (page == Editor)
			goBack(); // asks first when the broadcast has unsaved changes
		if (pages->currentIndex() != Editor) {
			pages->setCurrentIndex(SettingsPage);
			refreshWorkspace();
			refreshPlan();
		}
	}
	// A question answered Cancel leaves the page, and the gear, as they were.
	page = pages->currentIndex();
	settingsGear->setChecked(page == SettingsPage || page == SupportPage);
}

// GET /v1/billing, for every kind of sign-in: the workspace's credit
// (showCredit), and the plan, as the Chrome extension shows it, when signed
// in with VocalStack (a pasted key shows API KEY instead), kept with the
// workspace for its row in the menu. A key that may not read billing (403)
// has nothing said about its credit; only a refused key (401) signs out.
void Dock::refreshPlan()
{
	if (settings.apiKey.isEmpty())
		return;
	const QString key = settings.apiKey;
	if (creditKey != key) {
		// Another key or workspace: nothing of the last one's credit is said.
		creditKey = key;
		credit.reset();
		creditDismissed = CreditText::Kind::None;
		creditFastUntil = 0;
		showCredit();
	}
	// Read every few seconds, an answer can come after a later read's: it
	// is the older of the two, and is not taken. (A read that failed said
	// nothing, and stands in no other's way.)
	const quint64 asked = ++creditAsked;
	api->get("/v1/billing", [this, key, asked](int status, const QJsonDocument &doc, const QString &error) {
		if (key != settings.apiKey || asked < creditTaken)
			return;
		if (status == 200 || status == 403)
			creditTaken = asked;
		credit.onBilling(status, doc.object(), QDateTime::currentMSecsSinceEpoch());
		if (credit.rose())
			creditFastUntil = 0; // what the button was clicked for has happened
		scheduleCredit();
		showCredit();
		if (!error.isEmpty() || !settings.viaConnect)
			return; // left as it was
		const QJsonObject b = doc.object();
		const QString plan = b.value("enabled").toBool() ? b.value("plan").toObject().value("name").toString() : QString();
		if (plan != settings.plan) {
			settings.plan = plan;
			settings.save();
		}
	});
}

void Dock::showSupportUnread(int count)
{
	supportDot->setVisible(count > 0);
	settingsGear->setBadge(count > 0);
	settingsGear->setAccessibleDescription(count > 0 ? tr("Support replied") : QString());
	supportNote->setText(count == 0   ? tr("Contact the team or follow a request.")
			     : counted("The team replied to a request.", "The team replied to %n requests.", count));
}

void Dock::addWorkspace()
{
	if (changingWorkspace) {
		workspaceLogin->cancel();
		return;
	}
	workspaceError.clear();
	workspaceErrorOffersAdd = false;
	if (session->state() != Session::State::Idle) {
		showWorkspace();
		return;
	}
	changingWorkspace = true;
	showWorkspace();
	workspaceLogin->start(settings.workspace.id);
}

// Add workspace…'s answer: a key for the workspace picked, which joins the
// saved ones (or takes the place of its older key) and is put in use.
void Dock::workspaceChosen(const QString &key, const QString &account, const Workspace &workspace)
{
	if (session->state() != Session::State::Idle) {
		// Not kept: Connect revokes nothing on its own, so it is revoked.
		api->revoke(key, nullptr);
		workspaceError = tr("The workspace was not changed: captions started meanwhile. Stop captions, then "
				    "change the workspace.");
		workspaceErrorOffersAdd = false;
		showWorkspace();
		return;
	}
	workspaceError.clear();
	workspaceErrorOffersAdd = false;
	const bool signedOutBefore = settings.apiKey.isEmpty();
	const bool changed = takeKey(key, account, workspace, true);
	enterWorkspace(changed || signedOutBefore);
}

bool Dock::takeKey(const QString &key, const QString &account, const Workspace &workspace, bool viaConnect)
{
	// The workspace in use, kept as it is now.
	settings.saved = saved_list(settings);
	const bool same = !settings.apiKey.isEmpty() && workspace.known() && workspace.id == settings.workspace.id;
	if (!same && !(workspace.known() && saved_switch(settings, workspace.id)))
		saved_clear(settings); // a workspace new to this OBS
	// The workspace's older key, from Connect, signs itself out (VocalStack
	// revokes it on its own only for the same redirect address, and the
	// plugin's port changes every sign-in); its stream key goes with it,
	// as a stream key works only while the key that made it does. A pasted
	// key is the person's own, kept.
	if (!settings.apiKey.isEmpty() && settings.apiKey != key && settings.viaConnect) {
		retireKey(settings.apiKey, true, settings.streamKeyId);
		settings.streamKey.clear();
		settings.streamKeyId.clear();
		settings.serverUrl.clear();
	}
	settings.apiKey = key;
	settings.account = account;
	settings.viaConnect = viaConnect;
	if (workspace.known())
		settings.workspace = workspace;
	settings.save();
	return !same;
}

void Dock::enterWorkspace(bool changed)
{
	api->setKey(settings.apiKey);
	workspaceIcon = QImage();
	workspaceIconWanted.clear();
	if (!settings.workspaceIconVersion.isEmpty() &&
	    !workspaceIcon.loadFromData(Settings::loadWorkspaceIcon(settings.workspace.id)))
		settings.workspaceIconVersion.clear(); // the file is gone: fetched again
	if (changed) {
		// A broadcast open in the editor is the other workspace's.
		if (pages->currentIndex() == Editor) {
			editDirty = false;
			pages->setCurrentIndex(Main);
		}
		broadcastObjects.clear();
		broadcastOrder.clear();
		// Never what a list shows: the list is drawn again even when the
		// new workspace has no broadcasts either.
		broadcastsShown = QStringLiteral("\x01");
		appliedBroadcastId.clear();
		broadcastsAsk++; // the old workspace's answer, still on its way, is dropped
		fillBroadcasts();
		showBroadcastLink();
		loadScripts();
		metadataPanel->reset();
		metadataPanel->showBroadcast(); // the new workspace's own
	}
	settings.save();
	setWorkspace(settings.workspace);
	support->setActive(false); // the new key's requests and socket
	// Settings stays on screen when the switch came from there.
	showSignedIn(true, pages->currentIndex() != SignedOut);
	warm->refresh();
}

void Dock::switchWorkspace(const QString &id)
{
	if (id == settings.workspace.id || !switchingTo.isEmpty() || changingWorkspace)
		return;
	const QList<SavedWorkspace> list = saved_list(settings);
	const SavedWorkspace *to = saved_find(list, id);
	if (!to)
		return;
	workspaceError.clear();
	workspaceErrorOffersAdd = false;
	if (session->state() != Session::State::Idle) {
		workspaceError = tr("Stop captions to switch the workspace.");
		showWorkspace();
		return;
	}
	const SavedWorkspace target = *to;
	switchingTo = id;
	showWorkspace();
	// Checked first, as the iPhone app does: a key removed in the
	// dashboard meanwhile is found here, not after the switch.
	api->getWithKey(target.apiKey, "/v1/me", [this, target](int status, const QJsonDocument &doc, const QString &error) {
		switchingTo.clear();
		const QString name = workspaceLabel(target.workspace);
		if (settings.apiKey.isEmpty()) {
			showWorkspace();
			return;
		}
		if (session->state() != Session::State::Idle) {
			workspaceError = tr("The workspace was not changed: captions started meanwhile. Stop captions, "
					    "then change the workspace.");
		} else if (status == 401 || (status == 403 && !Api::isSuspended(status, doc))) {
			// Refused: removed here too, nothing left to revoke.
			saved_forget(settings, target.workspace.id);
			Settings::saveWorkspaceIcon(target.workspace.id, QByteArray());
			settings.save();
			workspaceError = tr("Sign in to %1 again.").arg(name);
			workspaceErrorOffersAdd = true;
		} else if (!error.isEmpty()) {
			workspaceError = tr("Couldn't switch to %1: %2").arg(name, error);
		} else if (saved_switch(settings, target.workspace.id)) {
			const QJsonObject me = doc.object();
			const Workspace named = Workspace::fromJson(me.value("workspace"));
			if (named.known() && named.id == settings.workspace.id)
				settings.workspace = named;
			if (me.value("displayName").isString() && settings.viaConnect)
				settings.account = me.value("displayName").toString();
			enterWorkspace(true);
			return;
		}
		showWorkspace();
	});
}

void Dock::forgetWorkspace(const QString &id)
{
	SavedWorkspace gone;
	if (!saved_forget(settings, id, &gone))
		return;
	retireKey(gone.apiKey, gone.viaConnect, gone.streamKeyId);
	Settings::saveWorkspaceIcon(id, QByteArray());
	settings.save();
}

void Dock::retireKey(const QString &key, bool viaConnect, const QString &streamKeyId)
{
	const QString revoke = viaConnect ? key : QString();
	// The stream key is deleted with the key that made it, then the key
	// signs itself out (POST /v1/connect/revoke).
	if (!streamKeyId.isEmpty())
		api->delQuiet(
			"/v1/rtmp/keys/" + streamKeyId,
			[this, revoke](int, const QJsonDocument &, const QString &) { api->revoke(revoke, nullptr); }, key);
	else
		api->revoke(revoke, nullptr);
}

// A pasted key is checked with a read before it is kept.
void Dock::useKey()
{
	const QString key = keyEdit->text().trimmed();
	if (key.isEmpty())
		return;
	api->setKey(key);
	signInStatus->setText(tr("Checking the key…"));
	set_level(signInStatus, "");
	api->get("/v1/me", [this, key](int, const QJsonDocument &doc, const QString &error) {
		if (!error.isEmpty()) {
			api->setKey(settings.apiKey);
			signInStatus->setText(tr("VocalStack refused the key: %1").arg(error));
			set_level(signInStatus, "error");
			return;
		}
		const QJsonObject me = doc.object();
		QStringList scopes;
		for (const QJsonValue s : me.value("scopes").toArray())
			scopes.append(s.toString());
		QStringList missing;
		for (const QString &need : {QStringLiteral("write"), QStringLiteral("recordings:publish")})
			if (!scopes.contains("*") && !scopes.contains(need))
				missing.append(need);
		if (!missing.isEmpty()) {
			api->setKey(settings.apiKey);
			signInStatus->setText(tr("This key cannot start captions: it lacks the %1 scope. Make one with "
						 "read, write and recordings:publish in Developers → API keys.")
						      .arg(missing.join(tr(" and "))));
			set_level(signInStatus, "error");
			return;
		}
		keyEdit->clear();
		signedIn(key, me.value("displayName").toString(), Workspace::fromJson(me.value("workspace")), false);
	});
}

// Sign-out forgets everything tied to the account, and removes the
// plugin's stream key from it.
void Dock::signOut(const QString &why)
{
	const bool wasIdle = session->state() == Session::State::Idle;
	session->stop();
	if (authPanel)
		authPanel->reset();
	workspaceLogin->cancel();
	workspaceError.clear();
	workspaceErrorOffersAdd = false;
	switchingTo.clear();
	const QString left = workspaceLabel(settings.workspace);
	if (why.isEmpty()) // a refused key cannot remove anything
		retireKey(settings.apiKey, settings.viaConnect, settings.streamKeyId);
	Settings::saveWorkspaceIcon(settings.workspace.id, QByteArray());
	workspaceIcon = QImage();
	workspaceIconWanted.clear();
	// Signed out of this workspace only: another saved one is put in use.
	// Not while a transcription was stopping: it still uses the settings.
	if (wasIdle && saved_leave(settings)) {
		if (!why.isEmpty()) {
			workspaceError = left.isEmpty() ? why : tr("Sign in to %1 again.").arg(left);
			workspaceErrorOffersAdd = true;
		}
		enterWorkspace(true);
		return;
	}
	settings = settings.signedOut();
	broadcastObjects.clear();
	broadcastOrder.clear();
	broadcastsShown.clear();
	appliedBroadcastId.clear();
	settings.save();
	warm->refresh(); // canStart false while the key still works
	api->setKey(QString());
	showSignedIn(false);
	signInStatus->setText(why);
	set_level(signInStatus, why.isEmpty() ? "" : "error");
}

// ---------------------------------------------------------------- lists

// The chip as chosen: a globe and Auto detect, or the language's flag and
// name (its code until the list has come).
void Dock::showSpoken()
{
	const QString lang = spokenBox->currentData().toString();
	ui::LanguageChip::Sentence s;
	s.badge = false;
	s.flag = lang.isEmpty() ? QStringLiteral("🌐") : languageFlags.value(lang);
	s.name = lang.isEmpty() ? tr("Auto detect") : spokenBox->currentText();
	spokenBox->setSentence(s);
	spokenBox->setAccessibleDescription(s.name);
}

// Auto detect (empty) or a language, from the chip's picker.
void Dock::chooseSpoken(const QString &lang, bool byHand)
{
	if (byHand)
		lastLanguage.setByHand();
	if (!lang.isEmpty() && spokenBox->findData(lang) < 0)
		spokenBox->addItem(lang.toUpper(), lang); // until the list arrives
	spokenBox->setCurrentIndex(qMax(0, spokenBox->findData(lang)));
	const bool changed = lang != settings.spokenLanguage;
	const QString was = settings.spokenLanguage;
	settings.spokenLanguage = lang;
	settings.save();
	if (changed)
		warm->languageChanged();
	if (changed && session->state() == Session::State::Live) {
		session->setSpokenLanguage(lang, was); // VocalStack takes it at once
		heard.clear();
		showHeard();
	}
	updateLiveSummary();
	applyCcLanguages(); // CC "As spoken" follows the spoken language
}

void Dock::loadLists()
{
	api->get("/v1/languages", [this](int, const QJsonDocument &doc, const QString &error) {
		spokenBox->clear();
		spokenBox->addItem(tr("Auto detect"), QString());
		if (!error.isEmpty()) {
			// The saved language stays choosable; the list is asked for
			// again when it is opened.
			obs_log(LOG_WARNING, "languages: %s", error.toUtf8().constData());
			if (!settings.spokenLanguage.isEmpty())
				spokenBox->addItem(settings.spokenLanguage, settings.spokenLanguage);
			spokenBox->setCurrentIndex(qMax(0, spokenBox->findData(settings.spokenLanguage)));
			showSpoken();
			return;
		}
		const QJsonObject o = doc.object();
		QHash<QString, QString> names, flags;
		for (const QJsonValue v : o.value("languages").toArray()) {
			const QJsonObject l = v.toObject();
			names.insert(l.value("code").toString(), language_name(l.value("name").toString()));
			flags.insert(l.value("code").toString(), l.value("flag").toString());
		}
		spokenBox->setFlags(flags);
		languageFlags = flags;
		spokenLanguages.clear();
		for (const QJsonValue c : o.value("transcription").toArray())
			spokenLanguages.append({names.value(c.toString(), c.toString()), c.toString()});
		sort_by_name(spokenLanguages);
		for (const auto &[name, code] : spokenLanguages)
			spokenBox->addItem(name, code);
		ui::setLanguageFlags(spokenBox, languageFlags, {{QString(), QStringLiteral("🌐")}});
		translationLanguages.clear();
		for (const QJsonValue c : o.value("translation").toArray())
			translationLanguages.append({names.value(c.toString(), c.toString()), c.toString()});
		sort_by_name(translationLanguages);
		SceneHub::instance()->setTranslationLanguages(translationLanguages);
		fillLanguageBoxes();
		spokenBox->setCurrentIndex(qMax(0, spokenBox->findData(settings.spokenLanguage)));
		showSpoken(); // by name, with its flag
		// A picker opened before the list came: it shows the list now.
		if (spokenPicker)
			ui::refreshLanguagePicker(spokenPicker, spokenPickerSetup());
		if (translatePicker)
			ui::refreshLanguagePicker(translatePicker, translatePickerSetup());
		if (ccPicker)
			ui::refreshLanguagePicker(ccPicker, ccPickerSetup());
		if (linkPicker)
			ui::refreshLanguagePicker(linkPicker, linkPickerSetup());
		updateLiveSummary();
		// A last language that came before the list: now it can be checked.
		if (lastLanguagePending) {
			lastLanguagePending = false;
			followLastLanguage(pendingLastLanguage, pendingAfterEnd, pendingLastTry);
		}
	});
}

// `choose`: the chosen broadcast's defaults are taken again (it was just
// made or edited). Otherwise only a broadcast chosen anew brings its
// defaults, so reopening the list keeps what the person set.
void Dock::loadBroadcasts(bool choose)
{
	broadcastsLoadedAt = QDateTime::currentMSecsSinceEpoch();
	const int ask = ++broadcastsAsk;
	api->getAll("/v1/broadcasts", "broadcasts",
		    [this, choose, ask](int, const QJsonDocument &doc, const QString &error) {
		if (ask != broadcastsAsk)
			return; // asked again since, or another workspace now
		if (!error.isEmpty()) {
			obs_log(LOG_WARNING, "broadcasts: %s", error.toUtf8().constData());
			broadcastsFailed = true;
			showBroadcastLink();
			return;
		}
		broadcastsFailed = false;
		broadcastObjects.clear();
		broadcastOrder.clear();
		for (const QJsonValue v : doc.object().value("broadcasts").toArray()) {
			const QJsonObject b = v.toObject();
			if (b.value("archivedAt").isString() || b.value("lifecycle").toString() == "archived")
				continue;
			const QString id = b.value("id").toString();
			broadcastObjects.insert(id, b);
			broadcastOrder.append(id);
			const QUrl u(b.value("shareUrl").toString());
			if (!u.host().isEmpty())
				shareHost = u.host();
		}
		if (!settings.broadcastId.isEmpty() && !broadcastObjects.contains(settings.broadcastId)) {
			settings.broadcastId.clear(); // deleted or archived since
			settings.save();
		}
		fillBroadcasts();
		metadataPanel->follow(); // the broadcast chosen may have changed
		if (choose || settings.broadcastId != appliedBroadcastId)
			applyBroadcastDefaults(settings.broadcastId);
		showMoreCaptions(); // its defaults are the broadcast's
		showBroadcastLink();
		updateLinks();
		loadScripts();
	});
}

// ---------------------------------------------------------------- scripts

static const qint64 SCRIPT_NEAR_MS = 12 * 3600 * 1000LL;
static const int SCRIPTS_SHOWN = 3;

void Dock::loadScripts()
{
	const QString id = settings.broadcastId;
	if (id != scriptsFor) {
		scripts.clear();
		chosenScript.clear();
		scriptPicked = false;
		scriptsFor = id;
		showScripts();
	}
	if (id.isEmpty())
		return;
	api->get("/v1/broadcasts/" + id + "/scripts", [this, id](int code, const QJsonDocument &doc, const QString &error) {
		if (id != settings.broadcastId)
			return;
		if (!error.isEmpty()) {
			if (code != 404)
				obs_log(LOG_WARNING, "scripts: %s", error.toUtf8().constData());
			return; // kept as they were
		}
		scripts.clear();
		for (const QJsonValue v : doc.object().value("scripts").toArray()) {
			const QJsonObject o = v.toObject();
			if (o.value("locked").toBool() || o.value("startedTranscriptionId").isString() || o.value("wordCount").toInt() <= 0)
				continue;
			scripts.append(o);
		}
		bool still = false;
		for (const QJsonObject &o : scripts)
			still = still || o.value("id").toString() == chosenScript;
		if (!still)
			chosenScript.clear(), scriptPicked = false;
		if (!scriptPicked) {
			// The one due nearest to now, within 12 hours.
			const QDateTime now = QDateTime::currentDateTimeUtc();
			qint64 best = SCRIPT_NEAR_MS + 1;
			chosenScript.clear();
			for (const QJsonObject &o : scripts) {
				const QDateTime at = QDateTime::fromString(o.value("scheduledAt").toString(), Qt::ISODate);
				if (!at.isValid())
					continue;
				const qint64 d = qAbs(now.msecsTo(at));
				if (d <= SCRIPT_NEAR_MS && d < best) {
					best = d;
					chosenScript = o.value("id").toString();
				}
			}
		}
		showScripts();
	});
}

static QString script_preview(const QString &html)
{
	QString t = html;
	t.replace(QRegularExpression("<br\\s*/?>", QRegularExpression::CaseInsensitiveOption), " ");
	t.remove(QRegularExpression("<[^>]*>"));
	t.replace("&nbsp;", " ").replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&#39;", "'").replace("&amp;", "&");
	return t.simplified();
}

void Dock::showScripts()
{
	for (QVBoxLayout *box : {scriptRows, scriptFoot})
		while (QLayoutItem *item = box->takeAt(0)) {
			if (item->widget())
				item->widget()->deleteLater();
			delete item;
		}
	scriptBlock->setVisible(!scripts.isEmpty() && session->state() == Session::State::Idle);
	if (scripts.isEmpty())
		return;
	ui::ScriptRow *chosenRow = nullptr;
	auto add = [this, &chosenRow](QVBoxLayout *box, ui::ScriptRow *row, const QString &id) {
		row->setSelected(id == chosenScript);
		row->setProperty("scriptId", id);
		if (id == chosenScript)
			chosenRow = row;
		// Only the rings change: the rows stay where they are.
		connect(row, &ui::ScriptRow::clicked, this, [this, id]() {
			chosenScript = id;
			scriptPicked = true;
			for (auto *r : scriptBlock->findChildren<ui::ScriptRow *>())
				r->setSelected(r->property("scriptId").toString() == chosenScript);
		});
		box->addWidget(row);
	};
	for (const QJsonObject &o : scripts) {
		const QDateTime at = QDateTime::fromString(o.value("scheduledAt").toString(), Qt::ISODate).toLocalTime();
		const int words = o.value("wordCount").toInt();
		add(scriptRows,
		    new ui::ScriptRow(at, script_preview(o.value("text").toString()),
				      counted("Script · 1 word", "Script · %Ln words", words)),
		    o.value("id").toString());
	}
	scriptRows->addStretch(1);
	add(scriptFoot, new ui::ScriptRow(QDateTime(), QString(), tr("Transcribe freely")), QString());

	// At most three rows high.
	const int shown = qMin<int>(SCRIPTS_SHOWN, int(scripts.size()));
	const int rowH = scriptRows->itemAt(0)->widget()->sizeHint().height();
	scriptScroll->setFixedHeight(shown * rowH + (shown - 1) * scriptRows->spacing());
	scriptCount->setText(scripts.size() > SCRIPTS_SHOWN ? tr("%n scripts", nullptr, int(scripts.size())) : QString());
	scriptScroll->verticalScrollBar()->setValue(0);
	if (chosenRow)
		QTimer::singleShot(0, this, [this, chosenRow]() { scriptScroll->ensureWidgetVisible(chosenRow, 0, 0); });
	updateScriptHint();
}

// Under a list longer than three: how many more, and which way.
void Dock::updateScriptHint()
{
	const int total = int(scripts.size());
	if (total <= SCRIPTS_SHOWN) {
		scriptHint->hide();
		return;
	}
	QScrollBar *bar = scriptScroll->verticalScrollBar();
	const int pitch = scriptRows->itemAt(0)->widget()->sizeHint().height() + scriptRows->spacing();
	const int first = qBound(1, int(qRound(double(bar->value()) / pitch)) + 1, total - SCRIPTS_SHOWN + 1);
	const int last = first + SCRIPTS_SHOWN - 1;
	if (bar->value() <= 0)
		scriptHint->setText(tr("↓  Scroll for %1 more").arg(total - SCRIPTS_SHOWN));
	else if (bar->value() >= bar->maximum())
		scriptHint->setText(tr("↑  %1–%2 of %3").arg(first).arg(last).arg(total));
	else
		scriptHint->setText(tr("↕  %1–%2 of %3").arg(first).arg(last).arg(total));
	scriptHint->show();
}

// Start, following the script picked.
void Dock::startSession(bool byHand)
{
	startByHand = byHand;
	metadataPanel->commitPending(); // a value still being typed goes too
	session->setScript(chosenScript);
	session->start();
}

// The list: none, the broadcasts, and "New broadcast…" at its end. Left as
// it is when nothing in it changed (it may be open).
void Dock::fillBroadcasts()
{
	QString shown;
	for (const QString &id : broadcastOrder)
		shown += id + '\t' + broadcastObjects.value(id).value("name").toString() + '\n';
	if (shown == broadcastsShown && broadcastBox->findData(QString::fromLatin1(LOADING)) < 0) {
		broadcastBox->setCurrentIndex(qMax(0, broadcastBox->findData(settings.broadcastId)));
		return;
	}
	broadcastsShown = shown;
	const QSignalBlocker quiet(broadcastBox);
	broadcastBox->clear();
	broadcastBox->addItem(tr("No broadcast (save only)"), QString());
	for (const QString &id : broadcastOrder)
		broadcastBox->addItem(broadcastObjects.value(id).value("name").toString(), id);
	broadcastBox->insertSeparator(broadcastBox->count());
	broadcastBox->addItem(tr("+ New broadcast…"), QString::fromLatin1(NEW_BROADCAST));
	broadcastBox->setCurrentIndex(qMax(0, broadcastBox->findData(settings.broadcastId)));
}

// Under the list: the chosen broadcast's link (and Copy), or why there is
// none, with what to do about it.
void Dock::showBroadcastLink()
{
	{
		const QJsonObject b = broadcastObjects.value(settings.broadcastId);
		SceneHub::instance()->setBroadcast(b.value("shareUrl").toString(), b.value("access").toString() == "private");
	}
	showStreamLink(); // a broadcast's link is the one to offer
	auto say = [this](const QString &text, const char *level, const QString &action) {
		broadcastLink->setFullText(text);
		set_level(broadcastLink, level);
		copyBroadcastButton->hide();
		broadcastAction->setText(action);
		broadcastAction->setVisible(!action.isEmpty());
	};
	if (broadcastsFailed) {
		say(tr("Couldn't load broadcasts"), "error", tr("Retry"));
		return;
	}
	if (broadcastBox->findData(QString::fromLatin1(LOADING)) >= 0) {
		say(tr("Loading…"), "", QString());
		return;
	}
	if (broadcastOrder.isEmpty()) {
		say(tr("Viewers need a link to follow along."), "", tr("Create one"));
		return;
	}
	const QJsonObject b = broadcastObjects.value(settings.broadcastId);
	const QString url = b.value("shareUrl").toString();
	if (b.isEmpty() || url.isEmpty()) {
		say(tr("The transcript is saved; no one follows it live."), "", QString());
		return;
	}
	const QString bare = QString(url).remove(QRegularExpression("^https?://"));
	broadcastLink->setFullText(b.value("access").toString() == "private" ? tr("Private · %1").arg(bare) : bare);
	set_level(broadcastLink, "");
	broadcastAction->hide();
	copyBroadcastButton->show();
}

void Dock::chooseBroadcast(const QString &id)
{
	const QString was = settings.broadcastId;
	settings.broadcastId = id;
	settings.save();
	if (session->state() != Session::State::Idle) {
		// While live: the transcription moves to it now. Its defaults
		// (language, speaker labels) are not taken: the stream keeps its own.
		{
			const QSignalBlocker quiet(broadcastBox);
			broadcastBox->setCurrentIndex(qMax(0, broadcastBox->findData(id)));
		}
		session->switchBroadcast(was);
		metadataPanel->showBroadcast();
		session->sendMetadata();
		showBroadcastLink();
		updateLinks();
		return;
	}
	{
		const QSignalBlocker quiet(broadcastBox);
		broadcastBox->setCurrentIndex(qMax(0, broadcastBox->findData(id)));
	}
	applyBroadcastDefaults(id);
	metadataPanel->showBroadcast();
	showBroadcastLink();
	updateLinks();
	loadScripts();
}

// The broadcast's own spoken language and speaker labels (and mode), as
// set in VocalStack, become the dock's. "None" changes nothing.
void Dock::applyBroadcastDefaults(const QString &id)
{
	appliedBroadcastId = id;
	if (id.isEmpty() || !broadcastObjects.contains(id))
		return;
	const QJsonObject s = broadcastObjects.value(id).value("settings").toObject();
	const QString lang = s.value("spokenLanguage").toString();
	const bool langChanged = lang != settings.spokenLanguage;
	settings.spokenLanguage = lang;
	if (s.value("speakerLabels").isString()) {
		settings.speakerLabels = s.value("speakerLabels").toString();
		CaptionTrack::setLabelMode(settings.speakerLabels);
		session->refreshSpeakerLabels();
	}
	if (s.value("latencyMode").isString())
		settings.latencyMode = s.value("latencyMode").toString();
	settings.save();
	spokenBox->setCurrentIndex(qMax(0, spokenBox->findData(settings.spokenLanguage)));
	set_speakers(speakersSwitch, settings.speakerLabels);
	showMoreCaptions();
	updateLiveSummary();
	applyCcLanguages();
	if (langChanged)
		warm->languageChanged();
}

// ---------------------------------------------------------------- broadcast editor

// A link made from a name, as the dashboard makes it: lower case, accents
// dropped, spaces to dashes, letters, digits and dashes only, at most 48.
static const int CODE_MAX = 48;
static QString slugify(const QString &title)
{
	QString r;
	for (const QChar c : title.trimmed().normalized(QString::NormalizationForm_D))
		if (c.category() != QChar::Mark_NonSpacing)
			r += c;
	r = r.toLower();
	r.replace(QRegularExpression("[\\s/]+"), "-");
	r.remove(QRegularExpression("[^a-z0-9-]"));
	r.replace(QRegularExpression("-+"), "-");
	if (r.size() > CODE_MAX) {
		r = r.left(CODE_MAX + 1);
		const int cut = int(r.lastIndexOf('-'));
		r = (cut >= 3 ? r.left(cut) : r.left(CODE_MAX));
		while (r.endsWith('-'))
			r.chop(1);
	}
	return r;
}

static const char *labels_note(const QString &value)
{
	if (value == "on")
		return QT_TR_NOOP("Each line in this transcript will be labelled with its speaker, even if only one person is talking.");
	if (value == "off")
		return QT_TR_NOOP("This transcript will be plain text with no speaker labels. Use this for a single speaker.");
	return QT_TR_NOOP("The voices in a session are counted first. If there's more than one, each line is labelled "
			  "with its speaker; if not, the transcript is plain text.");
}

QWidget *Dock::buildBroadcastEditor()
{
	auto *page = new QWidget;
	auto *outer = new QVBoxLayout(page);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(GAP_FIELD);
	{
		// (i): how broadcasts work, as beside BROADCAST on the main page.
		auto *info = new ui::InfoButton(tr("How broadcasts work"));
		connect(info, &QAbstractButton::clicked, this, [this] {
			ui::showBroadcastGuide(this, static_cast<QWidget *>(obs_frontend_get_main_window()));
		});
		outer->addWidget(pageHeader(&edTitle, &edSubtitle, info));
	}
	new QShortcut(QKeySequence(Qt::Key_Escape), page, this, [this]() { goBack(); }, Qt::WidgetWithChildrenShortcut);

	auto *content = new QWidget;
	auto *v = new QVBoxLayout(content);
	v->setContentsMargins(0, 0, 4, 0);
	v->setSpacing(0);
	auto dirty = [this]() { editDirty = true; };

	edName = new QLineEdit;
	edName->setPlaceholderText(tr("A name for your broadcast…"));
	connect(edName, &QLineEdit::textEdited, this, [this, dirty]() {
		dirty();
		if (editingId.isEmpty() && !editCodeTouched)
			edCode->setText(slugify(edName->text()));
		updateBroadcastEditor();
	});
	ui::field(v, tr("Broadcast name"), edName);
	v->addSpacing(GAP_FIELD);

	// The link: the host, then the part that is the broadcast's own.
	auto *lv = new QVBoxLayout;
	lv->setSpacing(GAP_LABEL);
	edLinkEyebrow = ui::eyebrow(tr("Public link"));
	lv->addWidget(edLinkEyebrow);
	auto *linkRow = new QHBoxLayout;
	linkRow->setSpacing(0);
	edLinkPrefix = new ui::ElidedLabel;
	edLinkPrefix->setProperty("role", "muted");
	edCode = new QLineEdit;
	edCode->setPlaceholderText("my-broadcast-link");
	edCode->setMaxLength(CODE_MAX);
	connect(edCode, &QLineEdit::textEdited, this, [this, dirty](const QString &text) {
		dirty();
		edLinkNote->clear();
		edCode->setProperty("invalid", false);
		ui::repolish(edCode);
		const QString slug = slugify(text);
		editCodeTouched = !slug.isEmpty();
		if (!editCodeTouched && editingId.isEmpty())
			edCode->setText(slugify(edName->text()));
		updateBroadcastEditor();
	});
	linkRow->addWidget(edLinkPrefix);
	linkRow->addWidget(edCode, 1);
	// An address reads left to right in every language: its two halves keep
	// that order where the rest of the page is mirrored.
	if (isRightToLeft()) {
		linkRow->setDirection(QBoxLayout::RightToLeft);
		edCode->setLayoutDirection(Qt::LeftToRight);
	}
	lv->addLayout(linkRow);
	edLinkNote = ui::muted();
	edLinkNote->setTextFormat(Qt::RichText);
	// A suggestion offered for a link that is taken: a click takes it.
	connect(edLinkNote, &QLabel::linkActivated, this, [this](const QString &code) {
		edCode->setText(code);
		edCode->setProperty("invalid", false);
		ui::repolish(edCode);
		edLinkNote->clear();
		editCodeTouched = true;
		editDirty = true;
		edError->clear();
		updateBroadcastEditor();
	});
	lv->addWidget(edLinkNote);
	v->addLayout(lv);
	v->addSpacing(GAP_FIELD);

	auto *av = new QVBoxLayout;
	av->setSpacing(GAP_LABEL);
	av->addWidget(ui::eyebrow(tr("Visibility")));
	edAccess = new ui::Segmented;
	edAccess->addOption(tr("Public"), "public");
	edAccess->addOption(tr("Private"), "private");
	connect(edAccess, &ui::Segmented::changed, this, [this, dirty]() {
		dirty();
		updateBroadcastEditor();
	});
	av->addWidget(edAccess);
	edAccessNote = ui::muted();
	av->addWidget(edAccessNote);
	edPasswordBlock = new QWidget;
	auto *pwv = new QVBoxLayout(edPasswordBlock);
	pwv->setContentsMargins(0, 8, 0, 0);
	pwv->setSpacing(GAP_LABEL);
	pwv->addWidget(ui::eyebrow(tr("Password")));
	auto *pwRow = new QHBoxLayout;
	pwRow->setSpacing(4);
	edPassword = new QLineEdit;
	edPassword->setEchoMode(QLineEdit::Password);
	connect(edPassword, &QLineEdit::textEdited, this, [this, dirty]() {
		dirty();
		updateBroadcastEditor();
	});
	edPasswordShow = ui::linkButton(tr("Show"));
	connect(edPasswordShow, &QToolButton::clicked, this, [this]() {
		const bool hidden = edPassword->echoMode() == QLineEdit::Password;
		edPassword->setEchoMode(hidden ? QLineEdit::Normal : QLineEdit::Password);
		edPasswordShow->setText(hidden ? tr("Hide") : tr("Show"));
	});
	pwRow->addWidget(edPassword, 1);
	pwRow->addWidget(edPasswordShow);
	pwv->addLayout(pwRow);
	av->addWidget(edPasswordBlock);
	v->addLayout(av);
	v->addSpacing(GAP_FIELD);

	auto *sv = new QVBoxLayout;
	sv->setSpacing(GAP_LABEL);
	// Two lines in a dock too narrow for it on one, as the name of Detect
	// speakers by default under it.
	auto *spokenName = ui::eyebrow(tr("Default spoken language"));
	spokenName->setWordWrap(true);
	sv->addWidget(spokenName);
	edSpokenMode = new ui::Segmented;
	edSpokenMode->addOption(tr("Auto detect"), "auto");
	edSpokenMode->addOption(tr("Custom"), "custom");
	sv->addWidget(edSpokenMode);
	edSpoken = new QComboBox;
	edSpoken->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	sv->addWidget(edSpoken);
	auto *spokenNote = ui::muted();
	sv->addWidget(spokenNote);
	auto spokenShown = [this, spokenNote]() {
		const bool custom = edSpokenMode->value().toString() == "custom";
		edSpoken->setVisible(custom);
		spokenNote->setText(custom ? tr("Every spoken segment is transcribed in this language.")
					   : tr("Each spoken segment gets its own detected language, so speakers can "
						"switch languages mid-conversation."));
	};
	connect(edSpokenMode, &ui::Segmented::changed, this, [spokenShown, dirty]() {
		dirty();
		spokenShown();
	});
	connect(edSpoken, &QComboBox::activated, this, dirty);
	spokenShown();
	v->addLayout(sv);
	v->addSpacing(GAP_FIELD);

	edLabels = speakers_switch();
	edLabelsNote = ui::muted();
	connect(edLabels, &ui::Segmented::changed, this, [this, dirty](const QVariant &value) {
		dirty();
		edLabelsNote->setText(tr(labels_note(value.toString())));
	});
	QWidget *labelsField = ui::field(v, tr("Detect speakers by default"), edLabels, edLabelsNote);
	static_cast<QLabel *>(labelsField->layout()->itemAt(0)->widget())->setWordWrap(true);
	v->addStretch(1);
	outer->addWidget(scrolling(content), 1);

	// Save stays in sight below the scrolling form, with what it waits for.
	edError = new QLabel;
	edError->setWordWrap(true);
	auto *foot = new QVBoxLayout;
	foot->setSpacing(6);
	foot->addWidget(edError);
	edSave = new QPushButton;
	edSave->setProperty("role", "primary");
	connect(edSave, &QPushButton::clicked, this, &Dock::saveBroadcast);
	connect(edName, &QLineEdit::returnPressed, this, [this]() {
		if (edSave->isEnabled())
			saveBroadcast();
	});
	foot->addWidget(edSave);
	outer->addLayout(foot);
	return page;
}

// The editor filled from the broadcast with `id`, or empty for a new one.
void Dock::openBroadcastEditor(const QString &id)
{
	const QJsonObject b = broadcastObjects.value(id);
	editingId = b.isEmpty() ? QString() : id;
	const bool editing = !editingId.isEmpty();
	const QJsonObject bs = b.value("settings").toObject();
	editingOrigCode = b.value("code").toString();
	editWasPrivate = b.value("access").toString() == "private";
	editCodeTouched = false;
	edTitle->setText(editing ? tr("Edit broadcast") : tr("New broadcast"));
	edSubtitle->setText(editing ? QString() : tr("One link: attach as many sessions as you like."));
	edSubtitle->setVisible(!editing);
	edSave->setText(editing ? tr("Save changes") : tr("Create broadcast"));
	edName->setText(b.value("name").toString());
	edLinkPrefix->setFullText((shareHost.isEmpty() ? QStringLiteral("live.vocalstack.com") : shareHost) + "/");
	edCode->setText(editingOrigCode);
	edCode->setProperty("invalid", false);
	ui::repolish(edCode);
	edAccess->setValue(editWasPrivate ? "private" : "public");
	edPassword->clear();
	edPassword->setEchoMode(QLineEdit::Password);
	edPasswordShow->setText(tr("Show"));
	edSpoken->clear();
	for (const auto &[name, code] : spokenLanguages)
		edSpoken->addItem(name, code);
	const QString lang = editing ? bs.value("spokenLanguage").toString() : settings.spokenLanguage;
	edSpokenMode->setValue(lang.isEmpty() ? "auto" : "custom");
	emit edSpokenMode->changed(edSpokenMode->value());
	edSpoken->setCurrentIndex(qMax(0, edSpoken->findData(lang.isEmpty() ? QStringLiteral("en") : lang)));
	const QString labels = bs.value("speakerLabels").toString(editing ? "off" : settings.speakerLabels);
	set_speakers(edLabels, labels);
	edLabelsNote->setText(tr(labels_note(edLabels->value().toString())));
	ui::setRole(edError, "muted");
	set_level(edError, "");
	edError->clear();
	edLinkNote->clear();
	updateBroadcastEditor();
	editDirty = false;
	pages->setCurrentIndex(Editor);
	edName->setFocus();
}

// What is missing, said above Save; Save waits for it.
void Dock::updateBroadcastEditor()
{
	const bool isPrivate = edAccess->value().toString() == "private";
	const bool editing = !editingId.isEmpty();
	edLinkEyebrow->setText(isPrivate ? tr("Private link") : tr("Public link"));
	edPasswordBlock->setVisible(isPrivate);
	edPassword->setPlaceholderText(editing && editWasPrivate ? tr("Leave empty to keep the password")
								 : tr("At least three characters"));
	edAccessNote->setText(isPrivate ? tr("Viewers need the password to read the transcript.")
					: tr("Anyone with the link can access the broadcast."));

	const QString name = edName->text().trimmed();
	const QString code = edCode->text();
	const QString password = edPassword->text();
	QString why;
	if (name.isEmpty())
		why = tr("Name the broadcast; its link is made from the name.");
	else if (code.size() < 6)
		why = tr("The link needs at least six characters.");
	else if (isPrivate && password.size() < 3 && !(editing && editWasPrivate && password.isEmpty()))
		why = tr("A private broadcast needs a password of at least three characters.");
	edSave->setEnabled(why.isEmpty());
	edSave->setToolTip(why);
	// A server's refusal stays until the next try; otherwise, what Save
	// waits for.
	if (edError->property("level").toString() != "error") {
		ui::setRole(edError, "muted");
		edError->setText(why);
	}

	if (!edLinkNote->text().contains("<a ")) // a taken link's suggestions stay until one is picked
		edLinkNote->setText(code.size() > 0 && code.size() < 6
					    ? tr("Links need at least six characters.")
					    : tr("Share this link with your viewers. The transcript and translations "
						 "appear there while captions run."));
	set_level(edLinkNote, code.size() > 0 && code.size() < 6 ? "warn" : "");
	edPassword->setProperty("invalid", isPrivate && !password.isEmpty() && password.size() < 3);
	ui::repolish(edPassword);
}

void Dock::saveBroadcast()
{
	set_level(edError, "");
	updateBroadcastEditor();
	if (!edSave->isEnabled())
		return;
	const bool editing = !editingId.isEmpty();
	const QString name = edName->text().trimmed();
	const QString code = slugify(edCode->text());
	const bool isPrivate = edAccess->value().toString() == "private";
	const QString password = edPassword->text();
	const bool custom = edSpokenMode->value().toString() == "custom";
	QJsonObject bsettings{
		{"spokenLanguage", custom ? QJsonValue(edSpoken->currentData().toString()) : QJsonValue()},
		{"speakerLabels", edLabels->value().toString()},
	};
	QJsonObject body{{"name", name}, {"access", isPrivate ? "private" : "public"}};
	if (isPrivate && !password.isEmpty())
		body.insert("password", password);
	else if (!isPrivate)
		body.insert("password", QJsonValue());
	if (!editing || code != editingOrigCode)
		body.insert("code", code);
	if (!editing) {
		// As the dashboard makes one: titles, summaries and text-to-speech of translations on.
		for (const char *f : {"summary", "title", "summaryTranslations", "translationTts"})
			bsettings.insert(f, true);
	}
	body.insert("settings", bsettings);
	const QString label = edSave->text();
	edSave->setEnabled(false);
	edSave->setText(editing ? tr("Saving…") : tr("Creating…"));
	auto done = [this, editing, label](int status, const QJsonDocument &doc, const QString &error) {
		edSave->setEnabled(true);
		edSave->setText(label);
		if (!error.isEmpty()) {
			if (status == 409) {
				// Said by the link itself, with the server's suggestions.
				QStringList links;
				for (const QJsonValue v : Api::errorDetails(doc).value("suggestions").toArray())
					links.append(anchor(this, v.toString(), v.toString()));
				edLinkNote->setText(links.isEmpty() ? tr("That link is taken. Pick another.")
								    : tr("That link is taken. Try %1").arg(links.join(", ")));
				set_level(edLinkNote, "warn");
				edCode->setProperty("invalid", true);
				ui::repolish(edCode);
				edError->clear();
			} else {
				ui::setRole(edError, "");
				edError->setText(editing ? tr("Could not save the broadcast: %1").arg(error)
							 : tr("Could not create the broadcast: %1").arg(error));
				set_level(edError, "error");
			}
			return;
		}
		settings.broadcastId = doc.object().value("id").toString();
		settings.save();
		editDirty = false;
		pages->setCurrentIndex(Main);
		loadBroadcasts(true); // and its defaults become the dock's
	};
	if (editing)
		api->patch("/v1/broadcasts/" + editingId, body, done);
	else
		api->post("/v1/broadcasts", body, QUuid::createUuid().toString(QUuid::WithoutBraces), done);
}

// ---------------------------------------------------------------- OBS

void Dock::shutdown()
{
	sceneCheck->stop(); // the scenes are going
	shuttingDown = true;
	trackReader->setTrack(0);
	setSample(false);
	updater->finishOnExit();
	if (restartWanted) {
		restartWanted = false;
		restartLapse->stop();
		Updater::restartAfterExit();
	}
	warm->end();
	login->cancel();
	creditFastUntil = 0;
	creditPoll->stop();
	session->stop();
}

void Dock::sceneCollectionLoading()
{
	if (shuttingDown) {
		translate.loaded = false;
		return;
	}
	applyTranslate(TranslateEvent::Loading);
	forget_hidden_captions(); // the items On video's switch hid were this collection's
}

void Dock::sceneCollectionLoaded()
{
	if (shuttingDown)
		return;
	// First when OBS has finished loading: the closed captions note may
	// name the service it streams to.
	if (!obsLoaded) {
		obsLoaded = true;
		showCcNote();
	}
	applyTranslate(TranslateEvent::Loaded);
	checkCaptionScenes();
}

void Dock::showFirstTime(QMainWindow *mainWindow)
{
	if (settings.dockShown)
		return;
	if (auto *dw = qobject_cast<QDockWidget *>(parentWidget())) {
		dw->setFloating(false);
		mainWindow->addDockWidget(Qt::RightDockWidgetArea, dw);
		dw->show();
	}
	settings.dockShown = true;
	settings.save();
}

void Dock::watchClose(QWidget *mainWindow)
{
	mainWindow->installEventFilter(this);
}

// On video's options, the transcript's buttons, the signed-out page or the
// main page itself at another width: fitted again.
// Closing OBS while live: the close waits (at most a few seconds) for the
// recording to stop, or it would stay live until VocalStack noticed the
// stream was gone. OBS holds its own close the same way.
bool Dock::eventFilter(QObject *watched, QEvent *event)
{
	const bool page = mainPage && watched == mainPage->viewport();
	if (watched == onVideoOptions || watched == transcriptActions || watched == signedOutContent || page) {
		if (event->type() == QEvent::Resize) {
			// On video's line is fitted to its width: a change of height
			// alone (which fitting it may itself bring) asks for nothing.
			const auto *resize = static_cast<QResizeEvent *>(event);
			if (watched == onVideoOptions && resize->size().width() == resize->oldSize().width())
				return QWidget::eventFilter(watched, event);
			if (watched == onVideoOptions)
				fitOnVideo();
			else if (page)
				fitMoreCaptions();
			else if (watched == signedOutContent)
				fitKeyToggle();
			else
				fitTranscript();
		}
		return QWidget::eventFilter(watched, event);
	}
	if (event->type() != QEvent::Close || session->state() == Session::State::Idle || closeHeld)
		return QWidget::eventFilter(watched, event);
	closeHeld = true;
	event->ignore();
	auto *mainWindow = static_cast<QWidget *>(watched);
	auto closeAgain = [mainWindow]() { QMetaObject::invokeMethod(mainWindow, "close", Qt::QueuedConnection); };
	QTimer::singleShot(5000, this, closeAgain);
	connect(session, &Session::stateChanged, this, [closeAgain](Session::State s) {
		if (s == Session::State::Idle)
			closeAgain();
	});
	session->stop();
	return true;
}
