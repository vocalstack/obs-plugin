#include "dock.hpp"

#include "api.hpp"
#include "auth-panel.hpp"
#include "caption-overlay.hpp"
#include "caption-feeds.hpp"
#include "caption-track.hpp"
#include "caption-plan.hpp"
#include "cc-picker.hpp"
#include "captions-guide.hpp"
#include "connect-login.hpp"
#include "cc-languages.hpp"
#include "cc608.hpp"
#include "scene-sources.hpp"
#include "stream-captions.hpp"
#include "stream-link.hpp"
#include "subtitles.hpp"
#include "transcript-panel.hpp"
#include "start-panel.hpp"
#include "ui.hpp"
#include "updater.hpp"
#include "warm-ping.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>
#include <util/config-file.h>

#include <QAbstractItemView>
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
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStandardItemModel>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>
#include <QVBoxLayout>

#include <cstring>
#include <algorithm>
#include <initializer_list>

using ui::GAP_FIELD;
using ui::GAP_LABEL;
using ui::GAP_SECTION;
// The CAPTIONS rows' controls (Add to scene, the CC language): one width.
static constexpr int CAPTION_CONTROL_W = 150;
// Between the main page's sections (BROADCAST, SPOKEN LANGUAGE, SEND, AUDIO,
// CAPTIONS): more than a field's gap, so each reads as its own group.
static constexpr int MAIN_SECTION_GAP = 28;
// Sign in and create an account in the dock (AuthPanel), on since the
// app sign-in API took "VocalStack for OBS" in production
// (2026-12-07); the browser sign-in stays for Google and company SSO.
static constexpr bool NATIVE_SIGN_IN = true;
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
// Below this width the two transcript buttons stack.
static const int NARROW = 340;

// The VocalStack logo, at 2x for sharp screens: white on OBS's dark themes,
// the dark one on a light theme.
static QPixmap logo_pixmap(bool dark)
{
	char *path = obs_module_file(dark ? "logo-white@2x.png" : "logo@2x.png");
	QPixmap pm(QString::fromUtf8(path ? path : ""));
	bfree(path);
	if (!pm.isNull())
		pm.setDevicePixelRatio(2);
	return pm;
}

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

// A page that scrolls when the dock is short.
static QScrollArea *scrolling(QWidget *content)
{
	auto *area = new QScrollArea;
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
		return QObject::tr("%1 s").arg(secs);
	if (secs < 3600)
		return QObject::tr("%1 min").arg(secs / 60);
	return QObject::tr("%1 h %2 min").arg(secs / 3600).arg((secs / 60) % 60, 2, 10, QChar('0'));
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
	// (that undid a Speaker labels or language picked here since).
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
	logoLabel = new QLabel;
	logoLabel->setToolTip(QStringLiteral("VocalStack"));
	head->addWidget(logoLabel, 0, Qt::AlignVCenter);
	head->addStretch(1);
	// Navigation, not an action: quiet, so the eye goes to the form.
	auto *dashboard = ui::linkButton(tr("Dashboard ↗"), nullptr, "muted");
	dashboard->setToolTip(tr("Open the VocalStack dashboard"));
	// While transcribing, straight to that transcription's live page.
	connect(dashboard, &QToolButton::clicked, this, [this]() {
		const bool live = session->state() != Session::State::Idle && !settings.transcriptionId.isEmpty();
		QDesktopServices::openUrl(QUrl(api->appBase() + (live ? "/transcriptions/" + settings.transcriptionId + "/live" : QString())));
	});
	head->addWidget(dashboard, 0, Qt::AlignVCenter);
	layout->addLayout(head);
	layout->addSpacing(GAP_SECTION);
	layout->addWidget(pages, 1);

	// Preview captions are in the language spoken; on or off as last set.
	settings.captionLanguage.clear();
	if (!settings.workspaceIconVersion.isEmpty() && !workspaceIcon.loadFromData(Settings::loadWorkspaceIcon()))
		settings.workspaceIconVersion.clear(); // the file is gone: fetched again
	pages->addWidget(buildSignedOut());
	pages->addWidget(buildSettings());
	pages->addWidget(buildSignedIn());
	pages->addWidget(buildBroadcastEditor());
	support = new SupportPanel(api, this);
	pages->addWidget(support);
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
		applyCcLanguages(); // As spoken follows
	});
	connect(session, &Session::listeners, this, [this](int n) {
		SceneHub::instance()->setListeners(n);
		liveListeners->setVisible(n >= 0);
		liveListeners->setText(tr("%n listening", nullptr, qMax(0, n)));
	});
	connect(session, &Session::caption, this, [this](const QString &speaker, const QString &text) {
		if (!qEnvironmentVariableIsEmpty("VOCALSTACK_DEBUG"))
			obs_log(LOG_INFO, "caption: %s %s", speaker.toUtf8().constData(), text.toUtf8().constData());
		if (overlay && previewCaptionsShown())
			overlay->setCaption(speaker, text);
	});

	// Whether the scenes show VocalStack Captions: read every second (a
	// source's show/hide also fires for multiview and properties windows,
	// so it can't say what the preview or the stream shows).
	sceneCheck = new QTimer(this);
	sceneCheck->setInterval(1000);
	connect(sceneCheck, &QTimer::timeout, this, &Dock::checkCaptionScenes);
	connect(sceneCheck, &QTimer::timeout, this, &Dock::showMeter);
	sceneCheck->start();
	checkCaptionScenes();

	// Instant start: while the dock is on screen, signed in, idle and in
	// use, VocalStack keeps an engine loaded for the next Start.
	warm = new WarmPing(
		api, this,
		[this]() {
			return !settings.apiKey.isEmpty() && session->state() == Session::State::Idle && isVisible() &&
			       !window()->isMinimized();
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
// logo and the links, when OBS's theme changes between dark and light.
void Dock::applyTheme()
{
	const ui::Theme theme = ui::Theme::of(this);
	darkTheme = theme.dark;
	setStyleSheet(theme.stylesheet());
	ui::polishFields(this);
	logoLabel->setPixmap(logo_pixmap(theme.dark));
	joinLabel->setText(tr("No account? %1").arg(anchor(this, "join", tr("Create one free"))));
	if (edLinkNote->text().contains("<a "))
		edLinkNote->clear();
	showUpdate();
}

void Dock::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::PaletteChange && ui::Theme::of(this).dark != darkTheme)
		applyTheme();
}

void Dock::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	transcriptButtons->setDirection(width() < NARROW ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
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
	v->addWidget(ui::muted(tr("Your audience reads live captions and translations at a link you share. You also "
				  "see them over the OBS preview; they never go into your stream.")));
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
	if (NATIVE_SIGN_IN) {
		v->addWidget(authPanel);
		v->addSpacing(GAP_SECTION);
		auto *orRow = new QHBoxLayout;
		orRow->setSpacing(8);
		orRow->addWidget(ui::rule(), 1, Qt::AlignVCenter);
		orRow->addWidget(ui::muted(tr("or")));
		orRow->addWidget(ui::rule(), 1, Qt::AlignVCenter);
		v->addLayout(orRow);
		v->addSpacing(GAP_SECTION);
	} else {
		authPanel->hide();
	}

	signInButton = new QPushButton(NATIVE_SIGN_IN ? tr("Continue in your browser") : tr("Sign in with VocalStack"));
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
		signInStatus->setText(QStringLiteral("%1  %2").arg(ui::SPINNER.at(signInFrame % ui::SPINNER.size()),
								  tr("Continue in your browser…")));
	});
	v->addSpacing(GAP_FIELD);

	// The API key, for those who have one, behind a link.
	keyToggle = ui::linkButton(tr("Use an API key instead ▸"));
	connect(keyToggle, &QToolButton::clicked, this, [this]() {
		const bool show = !keyRow->isVisible();
		keyRow->setVisible(show);
		keyToggle->setText(show ? tr("Use an API key instead ▾") : tr("Use an API key instead ▸"));
		if (show)
			keyEdit->setFocus();
	});
	v->addWidget(keyToggle, 0, Qt::AlignLeft);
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

void Dock::setSigningIn(bool waiting)
{
	signInButton->setEnabled(!waiting);
	cancelSignIn->setVisible(waiting);
	set_level(signInStatus, "");
	if (waiting) {
		signInFrame = 0;
		signInStatus->setText(QStringLiteral("%1  %2").arg(ui::SPINNER.at(0), tr("Continue in your browser…")));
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

	// Broadcast: the list, edit, and the link listeners open.
	auto *bv = new QVBoxLayout;
	bv->setSpacing(GAP_LABEL);
	{
		// BROADCAST (i): a broadcast's link stays the same every stream.
		auto *head = new QHBoxLayout;
		head->setContentsMargins(0, 0, 0, 0);
		head->setSpacing(6);
		head->addWidget(ui::eyebrow(tr("Broadcast")));
		auto *info = new ui::InfoButton(tr("Broadcasts"));
		connect(info, &QAbstractButton::clicked, this, [this] {
			ui::showBroadcastGuide(this, static_cast<QWidget *>(obs_frontend_get_main_window()));
		});
		head->addWidget(info, 0, Qt::AlignVCenter);
		head->addStretch(1);
		bv->addLayout(head);
	}
	auto *row = new QHBoxLayout;
	row->setSpacing(6);
	broadcastBox = new ui::ReloadingCombo;
	broadcastBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	broadcastBox->setMinimumContentsLength(8);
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
	copyBroadcastButton->setToolTip(tr("Copy the broadcast's link, for listeners"));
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
	v->addLayout(bv);

	// The broadcast's scripts, when it has any to follow.
	scriptBlock = new QWidget;
	auto *sv = new QVBoxLayout(scriptBlock);
	sv->setContentsMargins(0, MAIN_SECTION_GAP, 0, 0);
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
	v->addWidget(scriptBlock);

	// Auto detect / Custom, then the language chip.
	spokenBox = new ui::LanguageChip;
	spokenBox->addItem(tr("Auto detect"), QString());
	spokenBox->setToolTip(tr("The language you speak. To show captions in another language, choose it under "
				 "Captions, CC button."));
	connect(spokenBox, &ui::ReloadingCombo::aboutToShowPopup, this, [this]() {
		if (spokenLanguages.isEmpty())
			loadLists();
	});
	connect(spokenBox, &QComboBox::activated, this,
		[this]() { chooseSpoken(spokenBox->currentData().toString()); });
	spokenMode = new ui::Segmented;
	spokenMode->addOption(tr("Auto detect"), "auto",
			      tr("Each spoken segment gets its own detected language, so speakers can switch "
				 "languages mid-conversation."));
	spokenMode->addOption(tr("Custom"), "custom",
			      tr("Naming the spoken language improves accuracy on noisy recordings and heavy accents."));
	connect(spokenMode, &ui::Segmented::changed, this, [this](const QVariant &mode) {
		if (mode.toString() == "auto") {
			chooseSpoken(QString());
			return;
		}
		QString lang = lastCustomLanguage;
		if (lang.isEmpty())
			lang = QStringLiteral("en");
		chooseSpoken(lang);
	});
	// Whichever way the language changes (a broadcast's default, the
	// server's), the switch follows.
	connect(spokenBox, &QComboBox::currentIndexChanged, this, [this]() {
		const QString lang = spokenBox->currentData().toString();
		spokenMode->setValue(lang.isEmpty() ? "auto" : "custom");
		if (!lang.isEmpty())
			lastCustomLanguage = lang;
	});
	spokenMode->installEventFilter(this);
	// Side by side, or the chip under the switch when the dock is too narrow
	// for both.
	spokenRow = new QWidget;
	spokenLayout = new QBoxLayout(QBoxLayout::LeftToRight, spokenRow);
	spokenLayout->setContentsMargins(0, 0, 0, 0);
	spokenLayout->setSpacing(8);
	spokenLayout->addWidget(spokenMode, 1);
	spokenLayout->addWidget(spokenBox, 0, Qt::AlignLeft);
	spokenRow->installEventFilter(this);
	// Spoken language, Send and Audio track: hidden while live.
	inputBlock = new QWidget;
	auto *iv = new QVBoxLayout(inputBlock);
	iv->setContentsMargins(0, 0, 0, 0);
	iv->setSpacing(0);
	v->addWidget(inputBlock);
	spokenBlock = ui::field(iv, tr("Spoken language"), spokenRow);
	spokenBlock->layout()->setContentsMargins(0, MAIN_SECTION_GAP, 0, 0);

	sendSwitch = new ui::Segmented;
	sendSwitch->addOption(tr("Audio only"), false);
	sendSwitch->addOption(tr("Audio + video"), true, tr("Also keeps your video with the recording"));
	sendSwitch->setValue(settings.sendVideo);
	connect(sendSwitch, &ui::Segmented::changed, this, [this](const QVariant &value) {
		settings.sendVideo = value.toBool();
		settings.save();
		updateLiveSummary();
		showStreamLink(); // the video player, or captions to read
	});
	sendBlock = ui::field(iv, tr("Send"), sendSwitch);
	sendBlock->layout()->setContentsMargins(0, MAIN_SECTION_GAP, 0, 0);

	// AUDIO: which of OBS's audio tracks (a microphone-only one keeps game
	// audio and music out of the transcript), its level, what is on it.
	// Words only when something is wrong. Names as OBS's settings have
	// them, read again each time the list opens.
	audioTrackBox = new ui::ReloadingCombo;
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
	av->setContentsMargins(0, MAIN_SECTION_GAP, 0, 0);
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

	// Closed captions in OBS's own stream: off, or in languages. Can
	// change while live. The same pill as the spoken language, with CC for
	// its mark, saying the one language the CC button carries; it opens
	// the languages picker. The link's languages have a row of their own
	// under it, opening the same picker at the link's.
	streamLangBox = new ui::LanguageChip;
	streamLangBox->setMark(QStringLiteral("CC"));
	streamLangBox->setToolTip(tr("Closed captions in your stream"));
	streamLangBox->setOpener([this]() { openCcPicker(false); });
	linkBox = new ui::LanguageChip;
	linkBox->setMark(tr("LINK"));
	linkBox->setAccessibleName(tr("Link languages"));
	linkBox->setToolTip(tr("Languages viewers can choose at your link"));
	linkBox->setOpener([this]() { openCcPicker(true); });
	linkBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	connect(streamCaptions, &StreamCaptions::droppingChanged, this, &Dock::showCcNote);

	// CAPTIONS: one line per row, named by who sees them. Idle and live.
	auto *capBlock = new QWidget;
	auto *cv = new QVBoxLayout(capBlock);
	cv->setContentsMargins(0, MAIN_SECTION_GAP, 0, 0);
	cv->setSpacing(0);
	{
		// CAPTIONS (i): a guide to where each kind of caption shows, and who sees it.
		auto *head = new QHBoxLayout;
		head->setContentsMargins(0, 0, 0, 0);
		head->setSpacing(6);
		head->addWidget(ui::eyebrow(tr("Captions")));
		auto *info = new ui::InfoButton(tr("Captions"));
		connect(info, &QAbstractButton::clicked, this, [this] {
			ui::showCaptionsGuide(this, static_cast<QWidget *>(obs_frontend_get_main_window()));
		});
		head->addWidget(info, 0, Qt::AlignVCenter);
		head->addStretch(1);
		cv->addLayout(head);
	}
	cv->addSpacing(GAP_LABEL);
	// A row: its name, its controls on the right, a line under it that shows
	// only when it has something to say. Each CONTROL_H high (a switch's row
	// too), 8 px apart.
	auto captionRow = [cv](const QString &name, const QList<QWidget *> &controls, QLabel *note,
			       QVBoxLayout *into = nullptr, QWidget *under = nullptr) {
		if (!into)
			into = cv;
		if (into->count() > (into == cv ? 2 : 0))
			into->addSpacing(8);
		auto *row = new QVBoxLayout;
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(2);
		auto *topRow = new QWidget;
		topRow->setMinimumHeight(ui::CONTROL_H);
		auto *top = new QHBoxLayout(topRow);
		top->setContentsMargins(0, 0, 0, 0);
		top->setSpacing(8);
		auto *label = new QLabel(name);
		QFont f = label->font();
		f.setWeight(QFont::DemiBold);
		label->setFont(f);
		top->addWidget(label, 1);
		for (QWidget *c : controls)
			top->addWidget(c, 0, Qt::AlignVCenter);
		row->addWidget(topRow);
		if (under)
			row->addWidget(under);
		note->setWordWrap(true);
		note->hide();
		row->addWidget(note);
		into->addLayout(row);
	};
	// On video: the VocalStack Captions source in the program scene.
	sampleButton = ui::linkButton(tr("Sample"));
	sampleButton->setCheckable(true);
	sampleButton->setToolTip(tr("Show a sample caption for a minute, to place the box"));
	connect(sampleButton, &QToolButton::clicked, this, [this]() { setSample(!sampleOn); });
	inVideoPill = new QLabel(tr("✓ In scene"));
	inVideoPill->setProperty("role", "pill");
	addSceneButton = new QPushButton(tr("Add to scene"));
	addSceneButton->setProperty("role", "secondary");
	connect(addSceneButton, &QPushButton::clicked, this, [this]() {
		if (!add_captions_to_scene()) {
			sampleNote->setText(tr("No scene to add it to."));
			set_level(sampleNote, "warn");
			sampleNote->show();
		}
		checkCaptionScenes();
	});
	sampleNote = ui::muted();
	captionRow(tr("On video"), {sampleButton, inVideoPill, addSceneButton}, sampleNote);
	sampleTimer = new QTimer(this);
	sampleTimer->setSingleShot(true);
	sampleTimer->setInterval(60000);
	connect(sampleTimer, &QTimer::timeout, this, [this]() { setSample(false); });
	// CC button: CEA-608 in the stream.
	// The rows' controls one width, so their edges line up.
	streamLangBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	addSceneButton->setFixedWidth(CAPTION_CONTROL_W);
	inVideoPill->setFixedWidth(CAPTION_CONTROL_W);
	inVideoPill->setAlignment(Qt::AlignCenter);
	ccNote = ui::muted();
	ccNote->setTextFormat(Qt::RichText);
	// "Show them all with a link": this stream's link, made at Start.
	connect(ccNote, &QLabel::linkActivated, this, &Dock::createStreamLink);
	auto rule = [](const QString &text) {
		auto *l = ui::muted(text);
		l->setWordWrap(false);
		return l;
	};
	// Full width under its name, to say the language in words.
	captionRow(tr("CC button"), {rule(tr("one language"))}, ccNote, nullptr, streamLangBox);
	captionRow(tr("Link"), {rule(tr("viewers choose"))}, ui::muted(), nullptr, linkBox);
	// Under it, when its languages go on a link: how viewers get them, one
	// line, where the row's note goes. In a box that carries its gap, so
	// nothing stays behind while it is hidden.
	linkOffer = new ui::StreamLinkOffer;
	auto *offerBox = new QWidget;
	auto *ob = new QVBoxLayout(offerBox);
	ob->setContentsMargins(0, 2, 0, 0);
	ob->addWidget(linkOffer);
	offerBox->hide();
	cv->addWidget(offerBox);
	connect(linkOffer, &ui::StreamLinkOffer::undo, this, [this]() {
		settings.playerLink = false;
		settings.save();
		offerAsked = false;
		showStreamLink();
	});
	connect(linkOffer, &ui::StreamLinkOffer::retry, this, [this]() { makeStreamLink(settings.transcriptionId); });
	connect(linkOffer, &ui::StreamLinkOffer::create, this, &Dock::createStreamLink);
	connect(session, &Session::live, this, [this](const QString &id) {
		if (id != linkFor) {
			linkUrl.clear();
			linkError.clear();
		}
		const CaptionPlan plan = captionPlan();
		if (settings.playerLink && linkWanted(plan) && broadcastUrl().isEmpty())
			makeStreamLink(id);
		else
			showStreamLink();
	});
	// My preview: the overlay on OBS's preview, for the streamer alone.
	captionsToggle = new ui::Switch;
	captionsToggle->setAccessibleName(tr("My preview"));
	captionsToggle->setChecked(settings.showCaptions);
	connect(captionsToggle, &ui::Switch::toggled, this, [this](bool on) {
		settings.showCaptions = on;
		settings.save();
		if (!on && overlay)
			overlay->setCaption(QString(), QString());
		showPreviewToggle();
	});
	previewNote = ui::muted();
	captionRow(tr("My preview"), {captionsToggle}, previewNote);
	// More options: rarer choices, folded away until asked for. A row of its
	// own under a hairline, its name where the rows' names start and its
	// chevron where their controls end; folded, it says what is inside.
	cv->addSpacing(8);
	cv->addWidget(ui::rule());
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
	mv->setContentsMargins(12, 4, 12, 12);
	mv->setSpacing(0);
	cv->addWidget(moreCaptions);
	moreCaptions->hide();
	connect(moreCaptionsButton, &QAbstractButton::toggled, moreCaptions, &QWidget::setVisible);
	// Speaker labels: names before the words, in captions and the transcript.
	// Its three choices too wide for a row's right: under its name, as the
	// fields above are.
	{
		auto *label = new QLabel(tr("Speaker labels"));
		QFont f = label->font();
		f.setWeight(QFont::DemiBold);
		label->setFont(f);
		mv->addWidget(label);
	}
	mv->addSpacing(GAP_LABEL);
	speakersSwitch = new ui::Segmented;
	speakersSwitch->addOption(tr("When needed"), "auto");
	speakersSwitch->addOption(tr("On"), "on");
	speakersSwitch->addOption(tr("Off"), "off");
	speakersSwitch->setValue(settings.speakerLabels.isEmpty() ? "off" : settings.speakerLabels);
	CaptionTrack::setLabelMode(settings.speakerLabels);
	connect(speakersSwitch, &ui::Segmented::changed, this, [this](const QVariant &value) {
		settings.speakerLabels = value.toString();
		settings.save();
		CaptionTrack::setLabelMode(settings.speakerLabels);
		session->refreshSpeakerLabels();
		showMoreCaptions();
		if (sampleOn)
			setSample(true); // the sample's label follows
	});
	mv->addWidget(speakersSwitch);
	mv->addSpacing(2);
	mv->addWidget(ui::muted(tr("Follows the broadcast's default until you change it here.")));
	// My preview's background: the box behind the captions over the preview.
	auto *colorControls = new QWidget;
	auto *colorRow = new QHBoxLayout(colorControls);
	colorRow->setContentsMargins(0, 0, 0, 0);
	colorRow->setSpacing(6);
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
	colorRow->addWidget(captionColorReset);
	colorRow->addWidget(captionColorButton);
	// A row as the ones above are, 16 px under the speaker labels' note.
	mv->addSpacing(GAP_FIELD - 8);
	auto *bgNote = ui::muted(tr("The box behind the captions over your preview. Lower its opacity to see more of the scene."));
	captionRow(tr("Preview background"), {colorControls}, bgNote, mv);
	bgNote->show();
	showCaptionColor();
	v->addWidget(capBlock);
	setSample(false);

	// Start, or where it is and Stop, and under it the "Start with OBS"
	// switch: pinned at the bottom of the dock, under the page that scrolls
	// (added after it, below). The mode is settings.followObs, set here only.
	startPanel = new StartPanel;
	startPanel->setFollow(settings.followObs);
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
	endButton = new QPushButton;
	endButton->setProperty("role", "secondary");
	connect(endButton, &QPushButton::clicked, this, [this]() { followCutLink(settings.cutButton); });
	endCallout->addAction(endButton);
	connect(endCallout, &ui::Callout::dismissed, this, &Dock::clearEndNotice);
	endCallout->hide();
	startPanel->addNote(endCallout);
	connect(session, &Session::cut, this, &Dock::onCut);
	startPanel->addNote(idleStatus);

	// While live: a card under Stop.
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
	popOutButton = ui::linkButton(tr("Transcript ↗"), nullptr, "muted");
	popOutButton->setToolTip(tr("Show the live transcript in a window you can move to another monitor"));
	connect(popOutButton, &QToolButton::clicked, this, [this]() {
		if (transcriptPanel)
			transcriptPanel->popOut();
	});
	top->addWidget(popOutButton);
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
	cutoffButton = new QPushButton;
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
	transcriptBlock = new QWidget;
	auto *tv = new QVBoxLayout(transcriptBlock);
	tv->setContentsMargins(0, GAP_SECTION, 0, 0);
	tv->setSpacing(GAP_LABEL);
	transcriptEyebrow = ui::eyebrow(tr("Last transcript"));
	transcriptHead = new QWidget;
	auto *th = new QHBoxLayout(transcriptHead);
	th->setContentsMargins(0, 0, 0, 0);
	th->addWidget(transcriptEyebrow, 1, Qt::AlignVCenter);
	auto *closeTranscript = new QToolButton;
	closeTranscript->setText(QStringLiteral("✕"));
	closeTranscript->setToolTip(tr("Dismiss"));
	closeTranscript->setAccessibleName(tr("Dismiss"));
	closeTranscript->setAutoRaise(true);
	closeTranscript->setFixedSize(24, 24);
	closeTranscript->setProperty("role", "close");
	connect(closeTranscript, &QToolButton::clicked, this, [this]() {
		justEnded.clear();
		updateLinks();
	});
	th->addWidget(closeTranscript, 0, Qt::AlignVCenter);
	tv->addWidget(transcriptHead);
	transcriptButtons = new QBoxLayout(QBoxLayout::LeftToRight);
	transcriptButtons->setSpacing(6);
	openButton = new QPushButton(tr("Open transcript ↗"));
	openButton->setProperty("role", "secondary");
	connect(openButton, &QPushButton::clicked, this, &Dock::openTranscription);
	copyLinkButton = new QPushButton(tr("Copy share link"));
	copyLinkButton->setProperty("role", "secondary");
	copyLinkButton->setToolTip(tr("Copy a link anyone can read the transcription with"));
	// Wide enough for "✓ Link copied" too, so neither button jumps.
	const QFontMetrics fm(copyLinkButton->font());
	copyLinkButton->setMinimumWidth(
		qMax(fm.horizontalAdvance(tr("Copy share link")), fm.horizontalAdvance(tr("✓ Link copied"))) + 32);
	connect(copyLinkButton, &QPushButton::clicked, this, &Dock::copyTranscriptLink);
	transcriptButtons->addWidget(openButton, 1);
	transcriptButtons->addWidget(copyLinkButton, 1);
	tv->addLayout(transcriptButtons);
	youtubeButton = new QPushButton(tr("Copy for YouTube"));
	youtubeButton->setProperty("role", "secondary");
	youtubeButton->setToolTip(tr("Copy the title, summary and chapters, for a video's description. Chapter times "
				     "count from the start of the transcription."));
	connect(youtubeButton, &QPushButton::clicked, this, &Dock::copyForYouTube);
	tv->addWidget(youtubeButton);
	v->addWidget(transcriptBlock);
	v->addStretch(1);
	pv->addWidget(scrolling(content), 1);
	pv->addSpacing(12);
	pv->addWidget(startPanel);

	// Pinned below: a newer release, and who is signed in.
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
	pv->addSpacing(8);
	pv->addWidget(ui::rule());
	pv->addSpacing(6);
	auto *foot = new QHBoxLayout;
	foot->setSpacing(6);
	footMark = new ui::WorkspaceMark(18);
	footMark->hide();
	auto *account = new ui::ElidedLabel;
	account->setProperty("role", "muted");
	accountLabel = account;
	auto *settingsButton = ui::linkButton(QStringLiteral("⚙︎ ") + tr("Settings"));
	connect(settingsButton, &QToolButton::clicked, this, [this]() {
		pages->setCurrentIndex(SettingsPage);
		refreshWorkspace();
		refreshPlan();
	});
	settingsDot = new QLabel(QStringLiteral("●"));
	settingsDot->setProperty("role", "dot");
	settingsDot->setProperty("level", "live");
	settingsDot->setToolTip(tr("Support replied"));
	settingsDot->hide();
	foot->addWidget(footMark, 0, Qt::AlignVCenter);
	foot->addWidget(account, 1);
	foot->addWidget(settingsDot, 0, Qt::AlignVCenter);
	foot->addWidget(settingsButton);
	pv->addLayout(foot);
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
	settingsLiveNote = ui::muted(tr("Some settings can't change while transcribing."));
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

	// Workspace, first: where the key works, and Change for another one.
	// Shown once VocalStack has named the workspace.
	workspaceSection = new QWidget;
	auto *wsv = new QVBoxLayout(workspaceSection);
	wsv->setContentsMargins(0, 0, 0, GAP_SECTION - GAP_LABEL);
	wsv->setSpacing(v->spacing());
	wsv->addWidget(ui::eyebrow(tr("Workspace")));
	auto *wsCard = new ui::Card;
	wsv->addWidget(wsCard);
	auto *wsRow = new QWidget;
	auto *wsh = new QHBoxLayout(wsRow);
	wsh->setContentsMargins(0, 0, 0, 0);
	wsh->setSpacing(12);
	workspaceMark = new ui::WorkspaceMark(32);
	wsh->addWidget(workspaceMark, 0, Qt::AlignVCenter);
	auto *wsTexts = new QVBoxLayout;
	wsTexts->setSpacing(2);
	workspaceName = new ui::ElidedLabel;
	workspaceName->setElideMode(Qt::ElideRight);
	QFont wsFont = workspaceName->font();
	wsFont.setWeight(QFont::DemiBold);
	workspaceName->setFont(wsFont);
	wsTexts->addWidget(workspaceName);
	workspaceNote = ui::muted();
	workspaceNote->hide();
	wsTexts->addWidget(workspaceNote);
	wsh->addLayout(wsTexts, 1);
	planChip = new QLabel;
	planChip->setProperty("role", "chip");
	planChip->hide();
	wsh->addWidget(planChip, 0, Qt::AlignVCenter);
	changeWorkspaceButton = new QPushButton(tr("Change"));
	changeWorkspaceButton->setProperty("role", "secondary");
	changeWorkspaceButton->setAccessibleName(tr("Change workspace"));
	connect(changeWorkspaceButton, &QPushButton::clicked, this, &Dock::changeWorkspace);
	wsh->addWidget(changeWorkspaceButton, 0, Qt::AlignVCenter);
	wsCard->addRow(wsRow);
	workspaceSection->hide();
	v->addWidget(workspaceSection);

	// Account, under it.
	auto *ac = section(tr("Account"), true);
	signOutButton = new QPushButton(tr("Sign out"));
	signOutButton->setProperty("role", "secondary");
	connect(signOutButton, &QPushButton::clicked, this, [this]() { signOut(QString()); });
	auto *accountRow = ui::settingRow(QString(), QString(), signOutButton);
	auto *accountTexts = static_cast<QVBoxLayout *>(static_cast<QHBoxLayout *>(accountRow->layout())->itemAt(0)->layout());
	settingsAccount = static_cast<QLabel *>(accountTexts->itemAt(0)->widget());
	signOutNote = ui::muted(tr("Stop transcribing to sign out."));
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
	auto *supportTexts = static_cast<QVBoxLayout *>(static_cast<QHBoxLayout *>(supportRow->layout())->itemAt(0)->layout());
	supportNote = ui::muted(tr("Contact the team or follow a request."));
	supportNote->setWordWrap(true);
	supportTexts->addWidget(supportNote);
	supportDot = new QLabel(QStringLiteral("●"));
	supportDot->setProperty("role", "dot");
	supportDot->setProperty("level", "live");
	supportDot->setAccessibleName(tr("New reply"));
	supportDot->hide();
	static_cast<QHBoxLayout *>(supportRow->layout())->insertWidget(1, supportDot, 0, Qt::AlignVCenter);
	su->addRow(supportRow);

	// Transcription.
	auto *tx = section(tr("Transcription"));
	auto *nameBlock = new QVBoxLayout;
	nameBlock->setSpacing(GAP_LABEL);
	nameBlock->addWidget(new QLabel(tr("Name")));
	nameEdit = new QLineEdit;
	nameEdit->setPlaceholderText(tr("OBS on %1").arg(host_name()));
	nameEdit->setText(settings.transcriptionName);
	connect(nameEdit, &QLineEdit::editingFinished, this, [this]() {
		settings.transcriptionName = nameEdit->text().trimmed().left(200);
		settings.save();
	});
	nameBlock->addWidget(nameEdit);
	nameBlock->addWidget(ui::muted(tr("Optional. What the transcription is called in VocalStack.")));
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
	subBlock->addWidget(new QLabel(tr("Subtitles beside recordings")));
	subBlock->addWidget(subtitlesSwitch);
	subBlock->addWidget(ui::muted(tr("When an OBS recording stops, a subtitle file with the same name is saved "
					 "next to it, timed to the recording.")));
	rc->addLayoutRow(subBlock);
	rc->addRow(ui::settingRow(tr("Also translated into"), QString(), subtitleLangBox));

	// The plugin's sources.
	auto *sc = section(tr("In your scene"));
	auto *sceneNote = ui::muted(tr("Add these from the + under Sources. Unlike the preview captions, they show "
				       "in your stream and recordings.<br><br><b>VocalStack Captions</b>: live captions, in "
				       "the language you pick, styled as you like.<br><b>VocalStack Broadcast Link</b>: a QR "
				       "code of the broadcast link, and how many are listening."));
	sceneNote->setTextFormat(Qt::RichText);
	sceneNote->setWordWrap(true);
	sc->addRow(sceneNote);

	// Behaviour.
	auto *be = section(tr("Behaviour"));
	// Follow OBS is set where Start is (StartPanel), not here.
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
	checkUpdatesButton = new QPushButton(tr("Check for updates"));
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
	static_cast<QVBoxLayout *>(static_cast<QHBoxLayout *>(aboutRow->layout())->itemAt(0)->layout())
		->addWidget(checkUpdatesResult);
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

// More options, folded: what its choices are, beside its chevron.
void Dock::showMoreCaptions()
{
	const QString labels = settings.speakerLabels == QLatin1String("on")    ? tr("On")
			       : settings.speakerLabels == QLatin1String("off") ? tr("Off")
										 : tr("When needed");
	// Only what differs from the default: speaker labels Off (VocalStack's
	// default, whatever a broadcast says), the standard background.
	const QString byDefault = QStringLiteral("off");
	const QString current = settings.speakerLabels.isEmpty() ? QStringLiteral("off") : settings.speakerLabels;
	QStringList changed;
	if (current != byDefault)
		changed << tr("Speaker labels: %1").arg(labels);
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
		cutoffButton->setText(tr("Upgrade to %1").arg(t.upgradePlan.isEmpty() ? tr("Premium") : t.upgradePlan));
		cutoffLink = QStringLiteral("upgrade");
	} else if (t.button == CutoffText::Button::TalkToUs) {
		cutoffButton->setText(tr("Need longer? Talk to us"));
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
		endButton->setText(
			tr("Upgrade to %1")
				.arg(settings.cutUpgradePlan.isEmpty() ? tr("Premium") : settings.cutUpgradePlan));
	else if (settings.cutButton == QLatin1String("support"))
		endButton->setText(tr("Need longer? Talk to us"));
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

// The spoken language, what is sent and the audio track, in one line.
void Dock::updateLiveSummary()
{
	const QString lang = spokenBox->currentData().toString().isEmpty() ? tr("Auto detect") : spokenBox->currentText();
	QString text = QStringLiteral("%1 · %2").arg(lang, settings.sendVideo ? tr("Audio + video") : tr("Audio only"));
	if (settings.audioTrack != 1)
		text += QStringLiteral(" · ") + tr("Track %1").arg(settings.audioTrack);
	if (!session->followingScript().isEmpty())
		text += QStringLiteral(" · ") + tr("Following the script");
	liveSummary->setText(text);
}

void Dock::onState(Session::State s)
{
	const bool idle = s == Session::State::Idle;
	const bool stopping = s == Session::State::Stopping;
	if (stopping && liveSince.isValid())
		lastDurationS = liveSince.elapsed() / 1000;
	startPanel->setPhase(idle       ? startview::Phase::Idle
			     : stopping ? startview::Phase::Stopping
			     : s == Session::State::Starting ? startview::Phase::Starting
							     : startview::Phase::Live);

	if (s == Session::State::Starting) {
		clearEndNotice();
		dismissedNotices.clear();
		lastDurationS = -1;
		justEnded.clear();
		liveStatus->setText(tr("Connecting…"));
		set_level(liveStatus, "warn");
		liveLevel = Session::Level::Warn;
		liveListeners->hide();
	}
	if (s == Session::State::Live && !liveSince.isValid())
		liveSince.start();
	if (idle)
		liveSince.invalidate();
	liveCard->setVisible(!idle);
	showEndNotice();
	if (!idle) {
		idleStatus->hide();
		liveTick->start();
		tickLive();
	} else {
		liveTick->stop();
	}
	showPreviewToggle();

	// While live, the fields that cannot change give way to a summary.
	inputBlock->setVisible(idle);
	// The sample is for before going live.
	sampleButton->setVisible(idle);
	if (!idle) {
		setSample(false);
		sampleNote->hide();
	}
	scriptBlock->setVisible(idle && !scripts.isEmpty());
	// The script just recorded is no longer offered.
	if (idle && !settings.broadcastId.isEmpty())
		loadScripts();
	updateLiveSummary();
	liveSummary->setVisible(!idle);
	for (QWidget *w : std::initializer_list<QWidget *>{broadcastBox, editBroadcastButton, speakersSwitch, lockBox,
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
	const bool program = captions_in_program_scene(), preview = captions_in_preview_scene();
	if (sceneChecked && program == captionsInProgram && preview == captionsInPreview)
		return;
	sceneChecked = true;
	const bool wasShown = previewCaptionsShown();
	captionsInProgram = program;
	captionsInPreview = preview;
	if (wasShown && !previewCaptionsShown() && overlay)
		overlay->setCaption(QString(), QString());

	inVideoPill->setVisible(program);
	addSceneButton->setVisible(!program);
	if (sampleOn)
		setSample(true); // its line says where it shows, and the overlay follows
	else if (program)
		sampleNote->hide(); // "No scene to add it to." is over
	showPreviewToggle();
	showViewersSee();
}

// The Preview toggle: the person's choice, or Off and greyed while the
// preview's scene shows the captions (their choice comes back after).
void Dock::showPreviewToggle()
{
	// Set here, not by the person: no toggled() for it.
	const QSignalBlocker quiet(captionsToggle);
	const bool autoOff = captionsInPreview;
	captionsToggle->setChecked(previewCaptionsShown());
	captionsToggle->setEnabled(!autoOff);
	const QString spoken = settings.spokenLanguage;
	if (autoOff)
		previewNote->setText(tr("Off: your scene shows captions."));
	else if (spoken.isEmpty())
		previewNote->setText(tr("Only you see it, in the language you speak."));
	else
		previewNote->setText(tr("Only you see it, in %1, as you speak it.").arg(languageName(spoken)));
	previewNote->setVisible(autoOff || captionsToggle->isChecked());
}

void Dock::showViewersSee()
{
	viewersVideo->setText(captionsInProgram ? tr("✓  On video") : tr("–  Not on video"));
	const CaptionPlan plan = captionPlan();
	viewersCc->setText(plan.cc ? tr("✓  CC button: %1").arg(languageName(plan.ccLanguage)) : tr("–  CC button: off"));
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
	return cc_choice(settings.streamCaptions, settings.streamCaptionDefault, settings.streamCaptionLanguages);
}

CaptionPlan Dock::captionPlan() const
{
	return plan_captions(ccChoice(), settings.spokenLanguage);
}

// The CC languages picker, over the OBS window, as chosen now; Done
// applies what it says.
void Dock::openCcPicker(bool forLink)
{
	// Not loaded yet (offline at start): asked for again, for next time.
	if (translationLanguages.isEmpty())
		loadLists();
	ui::CcPickerSetup setup;
	for (const auto &[name, code] : translationLanguages)
		setup.languages << ui::CcPickerLanguage{name, code, languageFlags.value(code)};
	setup.choice = ccChoice();
	setup.forLink = forLink;
	setup.spoken = settings.spokenLanguage;
	setup.spokenName = settings.spokenLanguage.isEmpty() ? QString() : languageName(settings.spokenLanguage);
	setup.link = link_pick_from(LinkSettings{settings.playerLink, settings.broadcastId});
	setup.sendVideo = settings.sendVideo;
	for (const QString &id : broadcastOrder) {
		const QJsonObject b = broadcastObjects.value(id);
		setup.broadcasts << ui::CcPickerBroadcast{id, b.value("name").toString(), b.value("shareUrl").toString()};
	}
	ui::showCcPicker(this, static_cast<QWidget *>(obs_frontend_get_main_window()), setup,
			 [this](const ui::CcPickerResult &r) {
				 settings.streamCaptions = !r.choice.none();
				 settings.streamCaptionDefault = r.choice.ccDefault;
				 settings.streamCaptionLanguages = cc_languages(r.choice);
				 applyCcLanguages();
				 // How viewers get the languages on a link, with them.
				 const bool onLink = captionPlan().offerPlayer;
				 const LinkSettings now{settings.playerLink, settings.broadcastId};
				 const LinkSettings next = apply_link_pick(now, onLink, r.link);
				 const bool idle = session->state() == Session::State::Idle;
				 if (next.playerLink != now.playerLink) {
					 settings.playerLink = next.playerLink;
					 settings.save();
				 }
				 // The broadcast as the BROADCAST list chooses it; it can't
				 // change while live.
				 if (next.broadcastId != now.broadcastId && idle)
					 chooseBroadcast(next.broadcastId);
				 if (settings.playerLink && onLink && !idle && broadcastUrl().isEmpty() &&
				     !settings.transcriptionId.isEmpty() && linkUrl.isEmpty())
					 makeStreamLink(settings.transcriptionId);
				 else
					 showStreamLink();
				 if (r.newBroadcast && idle)
					 openBroadcastEditor(QString());
			 });
}

// The pill as chosen: the Default CC in words ("Off" when none).
void Dock::showCcChoice()
{
	const QSignalBlocker quiet(streamLangBox);
	const CcChoice choice = ccChoice();
	const QString current = choice.off() ? QString::fromLatin1(CC_OFF) : choice.ccDefault;
	streamLangBox->setCurrentIndex(qMax(0, streamLangBox->findData(current)));
	QString description = tr("CC button: %1").arg(choice.off() ? tr("Off") : languageName(choice.ccDefault));
	streamLangBox->setAccessibleDescription(description);

	// "🇪🇪 Estonian": the language CC shows, only that.
	const QString spoken = settings.spokenLanguage;
	const CaptionPlan plan = captionPlan();
	ui::LanguageChip::Sentence s;
	if (!plan.cc) {
		s.name = tr("Off"); // chosen, or CC can't show it: the note says so
		s.lit = false;
	} else if (plan.ccLanguage.isEmpty() && spoken.isEmpty()) {
		s.flag = QStringLiteral("🌐");
		s.name = tr("As spoken");
		s.tail = tr("the language you speak");
	} else {
		s.flag = languageFlags.value(plan.ccLanguage.isEmpty() ? spoken : plan.ccLanguage);
		s.name = languageName(plan.ccLanguage);
	}
	streamLangBox->setSentence(s);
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

// The CC button's one line: what's wrong, if anything; else, once set,
// how viewers get it. Nothing while it is off. The language is in the chip.
void Dock::showCcNote()
{
	QString text;
	const char *level = "";
	const CaptionPlan plan = captionPlan();
	auto names = [this](const QStringList &codes) {
		QStringList n;
		for (const QString &c : codes)
			n << languageName(c);
		return n.join(QStringLiteral(", ")).toHtmlEscaped();
	};
	if (!ccChoice().off()) {
		if (!plan.cc) {
			text = tr("CC can't show %1. Use the link.").arg(languageName(ccChoice().ccDefault).toHtmlEscaped());
			level = "warn";
		} else if (streamCaptions->dropping()) {
			text = tr("CC is dropping letters.");
			level = "warn";
		} else if (!plan.dropsLetters.isEmpty()) {
			text = tr("CC drops some %1 letters.").arg(names(plan.dropsLetters));
			if (!linkWanted(plan))
				text += QStringLiteral(" <a href=\"link\" style=\"color:%1; text-decoration:none;\">%2</a>")
						.arg(ui::Theme::of(this).brand, tr("Show them all with a link"));
			level = "warn";
		} else if (!linkWanted(plan)) {
			text = tr("Viewers turn it on in their player.");
		}
	}
	if (ccNote->text() != text)
		ccNote->setText(text);
	set_level(ccNote, level);
	ccNote->setVisible(!text.isEmpty());
}

// The chosen broadcast's link, for listeners; empty when none is chosen
// (or it has none).
QString Dock::broadcastUrl() const
{
	return broadcastObjects.value(settings.broadcastId).value("shareUrl").toString();
}

// Whether languages go on a link: some chosen for it, one CC can't show, or
// "Show them all with a link" asked for one CC drops letters of.
bool Dock::linkWanted(const CaptionPlan &plan) const
{
	return plan.offerPlayer || (offerAsked && !plan.dropsLetters.isEmpty());
}

// This stream's link: made now while live, else when transcribing starts.
void Dock::createStreamLink()
{
	offerAsked = true;
	settings.playerLink = true;
	settings.save();
	if (session->state() == Session::State::Live && !settings.transcriptionId.isEmpty())
		makeStreamLink(settings.transcriptionId);
	else
		showStreamLink();
}

// The Link row and the link in the live card, as things stand.
void Dock::showStreamLink()
{
	const CaptionPlan plan = captionPlan();
	const bool live = session->state() != Session::State::Idle;
	const QString broadcast = broadcastUrl();
	const bool wanted = linkWanted(plan);
	const LinkState state = link_state(wanted, LinkSettings{settings.playerLink, settings.broadcastId});
	ui::StreamLinkOffer::State st;
	st.kind = stream_link_kind(state == LinkState::Broadcast, settings.sendVideo);
	const bool made = live && !linkUrl.isEmpty() && linkFor == settings.transcriptionId;
	if (state == LinkState::Broadcast) {
		st.phase = ui::StreamLinkOffer::Phase::Ready;
		st.url = broadcast;
	} else if (state == LinkState::Unchosen) {
		// No link yet: Create.
	} else if (made) {
		st.phase = ui::StreamLinkOffer::Phase::Ready;
		st.url = linkUrl;
	} else if (live && !linkError.isEmpty()) {
		st.phase = ui::StreamLinkOffer::Phase::Failed;
		st.error = linkError;
	} else if (live) {
		st.phase = ui::StreamLinkOffer::Phase::Making;
	} else {
		st.phase = ui::StreamLinkOffer::Phase::Armed;
	}
	linkOffer->setState(st);
	// Live, a link that is there shows in the live card instead; a
	// broadcast's not loaded yet, nothing.
	const bool ready = st.phase == ui::StreamLinkOffer::Phase::Ready;
	linkOffer->parentWidget()->setVisible(state != LinkState::Nothing && !(ready && (live || st.url.isEmpty())));

	// The Link pill: the languages meant for it. A broadcast's link is
	// there with none chosen too, for viewers to pick any.
	QStringList codes = plan.extras;
	for (const QString &code : plan.cantShow + (wanted ? plan.dropsLetters : QStringList()))
		if (!codes.contains(code))
			codes << code;
	ui::LanguageChip::Sentence pill;
	pill.outline = true;
	QStringList names;
	for (const QString &code : codes) {
		const QString name = languageName(code);
		pill.several << qMakePair(languageFlags.value(code.isEmpty() ? settings.spokenLanguage : code), name);
		names << name;
	}
	pill.name = !names.isEmpty() ? names.first() : broadcast.isEmpty() ? tr("None") : tr("Any language");
	pill.lit = !broadcast.isEmpty() || state == LinkState::StreamLink;
	linkBox->setSentence(pill);
	linkBox->setAccessibleDescription(names.isEmpty() ? pill.name : names.join(QStringLiteral(", ")));

	const QString url = broadcast.isEmpty() ? (wanted ? st.url : QString()) : broadcast;
	const bool inCard = live && !url.isEmpty();
	viewersLinkName->setText(inCard ? tr("✓  %1: viewers choose")
						  .arg(ui::StreamLinkOffer::linkName(
							  broadcast.isEmpty() ? st.kind : StreamLink::Broadcast))
					: tr("–  No link"));
	viewersLink->setUrl(inCard ? url : QString());
	viewersLink->setVisible(inCard);
	showCcNote();
}

// The live transcription's link with every language: the one made for it
// before when there is one (a Start that took over), else a new one.
void Dock::makeStreamLink(const QString &id)
{
	if (id.isEmpty() || (linkMaking && linkFor == id))
		return;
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
		// Labelled as captions will be: none with Speaker labels off.
		const QString who = settings.speakerLabels == QLatin1String("off") ? QString() : tr("Speaker 1");
		const QString words = sample_text(settings.spokenLanguage, captionsInProgram || captionsInPreview);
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
	sampleButton->setText(on ? tr("Hide sample") : tr("Sample"));
	// A line only while it shows.
	sampleNote->setText(!on       ? QString()
			    : obsLive ? tr("Live: shown on your preview only.")
			    : !captionsInProgram ? tr("Preview only: add it to your scene.")
						 : tr("Drag it in the preview."));
	set_level(sampleNote, "");
	sampleNote->setVisible(on);
}

void Dock::toggle()
{
	if (settings.apiKey.isEmpty())
		return;
	if (session->state() == Session::State::Idle)
		startSession();
	else
		session->stop();
}

static bool obs_busy()
{
	return obs_frontend_streaming_active() || obs_frontend_recording_active();
}

void Dock::obsOutputStarted()
{
	if (settings.followObs && !settings.apiKey.isEmpty() && session->state() == Session::State::Idle)
		startSession();
	updateFollowHint();
	obsActivityChanged();
}

void Dock::obsOutputStopped()
{
	if (settings.followObs && !obs_busy())
		session->stop();
	updateFollowHint();
	obsActivityChanged();
}

void Dock::updateFollowHint()
{
	startPanel->setFollow(settings.followObs);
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
	editBroadcastButton->setToolTip(chosen ? tr("Edit this broadcast: name, link, visibility, language, speaker labels")
					       : tr("Make a broadcast: a link listeners open"));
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

// A share link of the transcription, made once per click (each is its own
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
				  onStatus(tr("Couldn't make a share link: %1")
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
		fill_cc_languages(model, translationLanguages, tr("Off"), tr("As spoken"), tr("Not on the CC button"));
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
// as soon as nothing is being transcribed.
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
			about = tr("%1 installs once you stop transcribing.").arg(latest);
		else if (waiting)
			about = tr("Version %1 is out.").arg(latest);
		else if (checkWanted && !updater->checkError().isEmpty())
			about = tr("Could not check: %1").arg(updater->checkError());
		else if (checkWanted)
			about = tr("You have the latest version.");
		else
			about = checkUpdatesResult->text().startsWith(tr("You have")) ? checkUpdatesResult->text() : QString();
		if (step != Updater::Step::Checking)
			checkWanted = false;
		checkUpdatesResult->setText(about);
		set_level(checkUpdatesResult, waiting && updater->problem() ? "warn" : "");
		checkUpdatesButton->setText(restartable ? restartText
							: waiting && !updater->problem() ? tr("Update now")
											 : tr("Check for updates"));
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
		text = tr("VocalStack for OBS %1 installs once you stop transcribing.").arg(latest);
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
	startPanel->setBlocked(blocked, tr("This version is no longer supported: update to keep transcribing"));
	if (blocked && idle) {
		idleStatus->setText(tr("Update to keep transcribing: this version is no longer supported. %1")
					    .arg(anchor(this, "update", tr("Update now"))));
		set_level(idleStatus, "error");
		idleStatus->show();
	}
}

QString Dock::restartBlocker() const
{
	QStringList busy;
	if (session->state() != Session::State::Idle)
		busy << tr("transcribing");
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
	readTrack();
	if (!in) {
		support->setActive(false);
		planChip->hide();
		return;
	}
	const QString who = settings.account.isEmpty() ? tr("an API key") : settings.account;
	settingsAccount->setText(tr("Signed in as <b>%1</b>").arg(who.toHtmlEscaped()));
	refreshWorkspace();
	refreshPlan();
	support->setActive(true);
	loadLists();
	loadBroadcasts();
	session->refreshLimits();
	updateLinks();
	// When signed in (nothing is sent before): whether a newer release is
	// out, now and every 8 hours.
	updater->check();
}

void Dock::signedIn(const QString &key, const QString &account, const Workspace &workspace, bool viaConnect)
{
	settings.apiKey = key;
	settings.account = account;
	settings.viaConnect = viaConnect;
	settings.save();
	api->setKey(key);
	setWorkspace(workspace);
	signInStatus->clear();
	showSignedIn(true);
	warm->refresh();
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
		Settings::saveWorkspaceIcon(QByteArray());
	}
	if (want.isEmpty()) {
		workspaceIconWanted.clear();
	} else if (workspaceIcon.isNull() && workspaceIconWanted != want) {
		workspaceIconWanted = want;
		api->fetch(w.iconUrl, [this, want](const QByteArray &png) {
			if (workspaceIconWanted != want)
				return;
			workspaceIconWanted.clear();
			QImage image;
			// Not fetched or not a picture: the initials stay, and the
			// next check asks again.
			if (png.isEmpty() || !image.loadFromData(png) || settings.workspace.iconVersion() != want)
				return;
			workspaceIcon = image;
			settings.workspaceIconVersion = want;
			settings.save();
			Settings::saveWorkspaceIcon(png);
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

// The footer and Settings → Workspace. Until VocalStack has named the
// workspace, both are as they were before workspaces: the account's name.
void Dock::showWorkspace()
{
	const Workspace &w = settings.workspace;
	const bool known = w.known() && !settings.apiKey.isEmpty();
	auto *foot = static_cast<ui::ElidedLabel *>(accountLabel);
	footMark->setWorkspace(w, workspaceIcon);
	footMark->setVisible(known);
	if (known) {
		foot->setFullText(w.name);
		foot->setToolTip(tr("Workspace: %1").arg(w.name));
		foot->setAccessibleName(tr("Workspace: %1").arg(w.name));
	} else {
		foot->setFullText(settings.account.isEmpty() ? tr("Signed in with an API key") : settings.account);
		foot->setAccessibleName(QString());
	}
	workspaceSection->setVisible(known);
	workspaceMark->setWorkspace(w, workspaceIcon);
	workspaceName->setFullText(w.name);
	workspaceName->setAccessibleName(tr("Workspace: %1").arg(w.name));

	// A pasted key shows its workspace; only a sign-in with VocalStack can
	// be run again for another one.
	const bool idle = session->state() == Session::State::Idle;
	changeWorkspaceButton->setVisible(settings.viaConnect);
	changeWorkspaceButton->setText(changingWorkspace ? tr("Cancel") : tr("Change"));
	changeWorkspaceButton->setAccessibleName(changingWorkspace ? tr("Cancel changing the workspace")
								   : tr("Change workspace"));
	changeWorkspaceButton->setEnabled(changingWorkspace || idle);
	QString note;
	const char *level = "";
	if (changingWorkspace) {
		note = tr("Choose a workspace in your browser…");
	} else if (!workspaceError.isEmpty()) {
		note = workspaceError;
		level = "error";
	} else if (!idle && settings.viaConnect) {
		note = tr("Stop transcribing to change the workspace.");
	}
	workspaceNote->setText(note);
	set_level(workspaceNote, level);
	workspaceNote->setVisible(!note.isEmpty());
}

// The plan, as the Chrome extension shows it: read from /v1/billing when
// signed in with VocalStack (a pasted key may not read billing; it shows
// API KEY instead).
void Dock::refreshPlan()
{
	if (settings.apiKey.isEmpty()) {
		planChip->hide();
		return;
	}
	if (!settings.viaConnect) {
		planChip->setText(tr("API KEY"));
		planChip->setProperty("tone", "mute");
		ui::repolish(planChip);
		planChip->show();
		return;
	}
	planChip->setProperty("tone", QVariant());
	ui::repolish(planChip);
	const QString key = settings.apiKey;
	api->get("/v1/billing", [this, key](int, const QJsonDocument &doc, const QString &error) {
		if (key != settings.apiKey || !settings.viaConnect)
			return;
		if (!error.isEmpty())
			return; // left as it was
		const QJsonObject b = doc.object();
		const QString plan = b.value("enabled").toBool() ? b.value("plan").toObject().value("name").toString() : QString();
		planChip->setText(plan);
		planChip->setVisible(!plan.isEmpty());
	});
}

void Dock::showSupportUnread(int count)
{
	supportDot->setVisible(count > 0);
	settingsDot->setVisible(count > 0);
	supportNote->setText(count == 0   ? tr("Contact the team or follow a request.")
			     : count == 1 ? tr("The team replied to a request.")
					  : tr("The team replied to %1 requests.").arg(count));
}

void Dock::changeWorkspace()
{
	if (changingWorkspace) {
		workspaceLogin->cancel();
		return;
	}
	workspaceError.clear();
	if (session->state() != Session::State::Idle) {
		showWorkspace(); // says to stop transcribing first
		return;
	}
	changingWorkspace = true;
	showWorkspace();
	workspaceLogin->start(settings.workspace.id);
}

// A key belongs to one workspace, so another workspace is another key.
// What the plugin kept from the old workspace is forgotten, as on sign-out;
// what the person set up in the dock stays.
void Dock::workspaceChosen(const QString &key, const QString &account, const Workspace &workspace)
{
	if (settings.apiKey.isEmpty())
		return;
	if (session->state() != Session::State::Idle) {
		workspaceError = tr("The workspace was not changed: transcribing started meanwhile. Stop transcribing, "
				    "then change the workspace.");
		showWorkspace();
		return;
	}
	workspaceError.clear();
	// The same workspace picked again: only the key is new.
	const bool same = workspace.known() && workspace.id == settings.workspace.id;
	// The old key from Connect signs itself out: VocalStack revokes it on
	// its own only for the same redirect address, and the plugin's port
	// changes every sign-in. A pasted key is the person's own, kept.
	// A stream key works only while the key that made it does, so it is
	// replaced with the key (the next Start makes one).
	const QString oldKey = settings.viaConnect && settings.apiKey != key ? settings.apiKey : QString();
	if (!same || !oldKey.isEmpty()) {
		// Sent with the old key, which made the stream key.
		if (!settings.streamKeyId.isEmpty())
			api->delQuiet("/v1/rtmp/keys/" + settings.streamKeyId,
				      [this, oldKey](int, const QJsonDocument &, const QString &) {
					      api->revoke(oldKey, nullptr);
				      });
		else
			api->revoke(oldKey, nullptr);
		settings.streamKey.clear();
		settings.streamKeyId.clear();
		settings.serverUrl.clear();
	}
	if (!same) {
		settings.transcriptionId.clear();
		settings.broadcastId.clear();
		settings.attachedBroadcastId.clear();
		settings.maxDurationS = 0;
		broadcastObjects.clear();
		broadcastOrder.clear();
		appliedBroadcastId.clear();
		fillBroadcasts();
		showBroadcastLink();
		loadScripts();
	}
	settings.apiKey = key;
	settings.account = account;
	settings.viaConnect = true;
	settings.save();
	api->setKey(key);
	setWorkspace(workspace);
	support->setActive(false); // the new key's requests and socket
	showSignedIn(true, true);
	warm->refresh();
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
			signInStatus->setText(tr("This key cannot transcribe: it lacks the %1 scope. Make one with read, "
						 "write and recordings:publish in Developers → API keys.")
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
	session->stop();
	if (authPanel)
		authPanel->reset();
	workspaceLogin->cancel();
	workspaceError.clear();
	workspaceIcon = QImage();
	workspaceIconWanted.clear();
	Settings::saveWorkspaceIcon(QByteArray());
	if (why.isEmpty()) { // a refused key cannot remove anything
		// A key from Connect signs itself out once the stream key is gone
		// (POST /v1/connect/revoke). A pasted key is the person's own, kept.
		const QString oldKey = settings.viaConnect ? settings.apiKey : QString();
		if (!settings.streamKeyId.isEmpty())
			api->delQuiet("/v1/rtmp/keys/" + settings.streamKeyId,
				      [this, oldKey](int, const QJsonDocument &, const QString &) {
					      api->revoke(oldKey, nullptr);
				      });
		else
			api->revoke(oldKey, nullptr);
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

// Auto detect (empty) or a language, from the chip or the switch.
void Dock::chooseSpoken(const QString &lang, bool byHand)
{
	if (byHand)
		lastLanguage.setByHand();
	if (!lang.isEmpty() && spokenBox->findData(lang) < 0)
		spokenBox->addItem(lang.toUpper(), lang); // until the list arrives
	spokenBox->setCurrentIndex(qMax(0, spokenBox->findData(lang)));
	const bool changed = lang != settings.spokenLanguage;
	settings.spokenLanguage = lang;
	settings.save();
	if (changed)
		warm->languageChanged();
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
			return;
		}
		const QJsonObject o = doc.object();
		QHash<QString, QString> names, flags;
		for (const QJsonValue v : o.value("languages").toArray()) {
			const QJsonObject l = v.toObject();
			names.insert(l.value("code").toString(), l.value("name").toString());
			flags.insert(l.value("code").toString(), l.value("flag").toString());
		}
		spokenBox->setFlags(flags);
		languageFlags = flags;
		spokenLanguages.clear();
		for (const QJsonValue c : o.value("transcription").toArray())
			spokenLanguages.append({names.value(c.toString(), c.toString()), c.toString()});
		std::sort(spokenLanguages.begin(), spokenLanguages.end());
		for (const auto &[name, code] : spokenLanguages)
			spokenBox->addItem(name, code);
		ui::setLanguageFlags(spokenBox, languageFlags, {{QString(), QStringLiteral("🌐")}});
		translationLanguages.clear();
		for (const QJsonValue c : o.value("translation").toArray())
			translationLanguages.append({names.value(c.toString(), c.toString()), c.toString()});
		std::sort(translationLanguages.begin(), translationLanguages.end());
		SceneHub::instance()->setTranslationLanguages(translationLanguages);
		fillLanguageBoxes();
		spokenBox->setCurrentIndex(qMax(0, spokenBox->findData(settings.spokenLanguage)));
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
	api->getAll("/v1/broadcasts", "broadcasts",
		    [this, choose](int, const QJsonDocument &doc, const QString &error) {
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
				      words == 1 ? tr("Script · 1 word") : tr("Script · %1 words").arg(QLocale().toString(words))),
		    o.value("id").toString());
	}
	scriptRows->addStretch(1);
	add(scriptFoot, new ui::ScriptRow(QDateTime(), QString(), tr("Transcribe freely")), QString());

	// At most three rows high.
	const int shown = qMin<int>(SCRIPTS_SHOWN, int(scripts.size()));
	const int rowH = scriptRows->itemAt(0)->widget()->sizeHint().height();
	scriptScroll->setFixedHeight(shown * rowH + (shown - 1) * scriptRows->spacing());
	scriptCount->setText(scripts.size() > SCRIPTS_SHOWN ? tr("%1 scripts").arg(scripts.size()) : QString());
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
void Dock::startSession()
{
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
		say(tr("Listeners need a broadcast link to follow along."), "", tr("Create one"));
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
	settings.broadcastId = id;
	settings.save();
	{
		const QSignalBlocker quiet(broadcastBox);
		broadcastBox->setCurrentIndex(qMax(0, broadcastBox->findData(id)));
	}
	applyBroadcastDefaults(id);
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
	speakersSwitch->setValue(settings.speakerLabels);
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
	return QT_TR_NOOP("The voices in this recording are counted first. If there's more than one, each line is labelled "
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
		auto *info = new ui::InfoButton(tr("Broadcasts"));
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
	sv->addWidget(ui::eyebrow(tr("Default spoken language")));
	edSpokenMode = new ui::Segmented;
	edSpokenMode->addOption(tr("Auto detect"), "auto");
	edSpokenMode->addOption(tr("Custom"), "custom");
	sv->addWidget(edSpokenMode);
	edSpoken = new QComboBox;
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

	edLabels = new ui::Segmented;
	edLabels->addOption(tr("When needed"), "auto");
	edLabels->addOption(tr("On"), "on");
	edLabels->addOption(tr("Off"), "off");
	edLabelsNote = ui::muted();
	connect(edLabels, &ui::Segmented::changed, this, [this, dirty](const QVariant &value) {
		dirty();
		edLabelsNote->setText(tr(labels_note(value.toString())));
	});
	ui::field(v, tr("Default speaker labels"), edLabels, edLabelsNote);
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
	edSubtitle->setText(editing ? QString() : tr("One link: attach as many live transcriptions as you like."));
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
	edLabels->setValue(labels.isEmpty() ? "off" : labels);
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
	edAccessNote->setText(isPrivate ? tr("Listeners need the password to read the transcript.")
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
					    : tr("Share this link with your audience. The transcript and translations "
						 "appear there while you record."));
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
	session->stop();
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

// Closing OBS while live: the close waits (at most a few seconds) for the
// recording to stop, or it would stay live until VocalStack noticed the
// stream was gone. OBS holds its own close the same way.
bool Dock::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == spokenRow) {
		if (event->type() == QEvent::Resize || event->type() == QEvent::Show) {
			const int both = spokenMode->minimumSizeHint().width() + spokenLayout->spacing() +
					 spokenBox->sizeHint().width();
			spokenLayout->setDirection(spokenRow->width() < both ? QBoxLayout::TopToBottom
									    : QBoxLayout::LeftToRight);
		}
		return QWidget::eventFilter(watched, event);
	}
	// The language chip as tall as Auto detect / Custom beside it.
	if (watched == spokenMode) {
		if (event->type() == QEvent::Resize || event->type() == QEvent::Show)
			spokenBox->setFixedHeight(spokenMode->height());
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
