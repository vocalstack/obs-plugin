#pragma once

#include "language-picker.hpp"
#include "captions-strip.hpp"
#include <QDialog>
#include <QPointer>

#include "session.hpp"
#include "credit.hpp"
#include "metadata-panel.hpp"
#include "last-language.hpp"
#include "heard-languages.hpp"
#include "support.hpp"
#include "track-meter.hpp"
#include "settings.hpp"

#include <QElapsedTimer>
#include <QVariantAnimation>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QPointer>
#include <QWidget>

class Api;
class ConnectLogin;
class QAction;
class QComboBox;
class QLabel;
class QLineEdit;
class QMainWindow;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTimer;
class QBoxLayout;
class QToolButton;
class QVBoxLayout;
class RecordingSubtitles;
class StartPanel;
struct CaptionPlan;
struct CcChoice;
struct LinkPick;
class StreamCaptions;
class TranscriptPanel;
class Updater;
class WarmPing;

namespace ui {
class Callout;
class Disclosure;
class ElidedLabel;
class FitButton;
class IconButton;
class LanguageChip;
class LinkLine;
class NoteMark;
class OptionsLine;
class ReloadingCombo;
class Segmented;
class SpokenChoice;
class StreamLinkOffer;
class Switch;
class WorkspaceButton;
class WorkspaceMark;
} // namespace ui

// The VocalStack dock: sign-in, then what to send and where, Start/Stop,
// and how it is going; settings and the broadcast editor are pages of
// their own.
class Dock : public QWidget {
	Q_OBJECT

public:
	explicit Dock(QWidget *parent = nullptr);
	~Dock() override;

	// OBS started or stopped streaming or recording: with "Start with
	// stream or recording" on, captions start with the first and stop when
	// neither runs.
	void obsOutputStarted();
	void obsOutputStopped();
	// The replay buffer or the virtual camera started or stopped: whether
	// OBS may be restarted changed.
	void obsActivityChanged();
	// OBS is about to stream, record, keep a replay buffer or run the
	// virtual camera: the sample caption goes, before a frame of it does.
	void obsGoingLive();
	// OBS is closing: end the session.
	void shutdown();
	// A scene collection about to load, and loaded (OBS started, another
	// chosen): its VocalStack Captions sources are its own, not new ones.
	void sceneCollectionLoading();
	void sceneCollectionLoaded();
	void watchClose(QWidget *mainWindow);
	// OBS adds a plugin's dock hidden: on the first run, put it on the
	// right of the main window.
	void showFirstTime(QMainWindow *mainWindow);
	// The transcript panel's dock: fed by the session.
	void setTranscriptPanel(TranscriptPanel *panel);
	// Start when idle, else stop: the dock's button, and the
	// "VocalStack: Start/Stop captions" hotkey. No start while Start is
	// disabled for an unsupported version.
	void toggle();
	// The hotkeys that only start, and only stop: nothing when captions
	// already run, or don't; no start from an unsupported version either.
	void startCaptions();
	void stopCaptions();
	// Tools → VocalStack: the dock shown, in front of the docks it shares
	// a place with, or of OBS's window when it floats.
	void bringToFront();
	// OBS's recording, for the subtitles written beside it.
	enum class Recording { Started, Stopped, Paused, Resumed };
	void recordingChanged(Recording r);

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void changeEvent(QEvent *event) override;

private:
	enum Page { SignedOut, SettingsPage, Main, Editor, SupportPage };

	QWidget *buildSignedOut();
	QWidget *buildSignedIn();
	QWidget *buildSettings();
	QWidget *buildBroadcastEditor();
	// A page's header: ‹ back to the main page, a title, a subtitle.
	QWidget *pageHeader(QLabel **titleLabel, QLabel **subtitleLabel = nullptr, QWidget *beside = nullptr);
	void applyTheme();
	void showSignedIn(bool in);
	// `stay`: the page on screen stays (Settings, after a workspace change).
	void showSignedIn(bool in, bool stay);
	void signedIn(const QString &key, const QString &account, const Workspace &workspace, bool viaConnect);
	// The workspace the key belongs to, as the API just named it: kept, and
	// its icon fetched when it is another one than the icon kept.
	void setWorkspace(const Workspace &workspace);
	// Asks VocalStack which workspace the key belongs to (a rename or a new
	// icon in the dashboard reaches the plugin this way).
	void refreshWorkspace();
	void showWorkspace();
	// The header's workspace menu: the workspace in use, its plan and who
	// is signed in; every saved workspace (a click switches, ✕ removes);
	// Add workspace…, Manage workspaces and Sign out.
	void openWorkspaceMenu();
	// The header's gear: Settings, or back from it.
	void toggleSettings();
	// The name a workspace goes by in the dock ("Personal workspace").
	QString workspaceLabel(const Workspace &w) const;
	// Add workspace…: the consent screen, where a workspace is picked; its
	// answer is a key for it, which joins the saved ones and is put in use.
	// Again while waiting: cancels.
	void addWorkspace();
	void workspaceChosen(const QString &key, const QString &account, const Workspace &workspace);
	// A new key for `workspace`, with what this OBS kept for that workspace
	// when it was here before (else nothing); the workspace in use before
	// stays saved as it was. True when the workspace changed.
	bool takeKey(const QString &key, const QString &account, const Workspace &workspace, bool viaConnect);
	// After the workspace in use changed (a switch, a sign-in, a sign-out
	// with others saved): the API, the icon and the pages follow it, and
	// everything is read again as after a sign-in.
	void enterWorkspace(bool changed);
	// A saved workspace put in use, once VocalStack still takes its key;
	// a refused key is removed, and the header says to sign in again.
	void switchWorkspace(const QString &id);
	void forgetWorkspace(const QString &id);
	// A key no longer kept: its stream key deleted, and a Connect key
	// revoked (a pasted key is the person's own, kept).
	void retireKey(const QString &key, bool viaConnect, const QString &streamKeyId);
	void signOut(const QString &why);
	void useKey();
	// `provider`: the SOCIAL_PROVIDERS id the browser signs in with; empty
	// for the Connect page's own sign-in.
	void setSigningIn(bool waiting, const QString &provider = QString());
	void loadLists();
	void loadBroadcasts(bool choose = false);
	void fillBroadcasts();
	void showBroadcastLink();
	void copyBroadcastLink();
	void copyTranscriptLink();
	void openTranscription();
	// The last transcription's title, summary and chapters, for a YouTube
	// description.
	void copyForYouTube();
	// The translation languages into the lists that offer them.
	void fillLanguageBoxes();
	// The audio tracks as OBS names them (Settings → Output).
	void fillAudioTracks();
	// A note under Start while idle, as neither good nor bad.
	void showIdleNote(const QString &text);
	void onState(Session::State s);
	void onStatus(const QString &text, Session::Level level);
	void showNotices(const QStringList &warnings, const QStringList &errors);
	// Back to the main page; from the editor, after asking when something
	// was changed.
	void goBack();
	void updateLiveSummary();
	void showHeard();
	void tickLive();
	void updateFollowHint();
	void updateLinks();
	void showUpdate();
	// What must stop before OBS may be restarted, as a sentence; empty when
	// nothing is in the way.
	QString restartBlocker() const;
	// Restart OBS, after an update was installed: OBS is asked to quit as
	// its own Quit does, and starts again once it has (shutdown()).
	void restartObs();
	// A broadcast was chosen: its capture settings become the dock's.
	void applyBroadcastDefaults(const QString &id);
	// The broadcast `id` ("" for none) chosen in the BROADCAST list: saved,
	// its defaults, its link and scripts follow.
	void chooseBroadcast(const QString &id);
	// The chosen broadcast's scripts not yet recorded, and which one Start
	// follows (by default the one due nearest to now within 12 h).
	void loadScripts();
	void showScripts();
	// `byHand`: the button, Start now or a hotkey; not OBS's stream or
	// recording starting it.
	void startSession(bool byHand);
	void openBroadcastEditor(const QString &id);
	void updateBroadcastEditor();
	void saveBroadcast();

	Api *api;
	Settings settings;
	Session *session;
	ConnectLogin *login;
	// Change's own sign-in, so cancelling it leaves the key in use alone.
	ConnectLogin *workspaceLogin;
	bool changingWorkspace = false;
	QString workspaceError;
	// The workspace's own icon (null: none), and the icon being fetched.
	QImage workspaceIcon;
	QString workspaceIconWanted;
	WarmPing *warm = nullptr;
	Updater *updater;
	bool closeHeld = false;
	bool darkTheme = true;
	QStackedWidget *pages;
	QLabel *joinLabel;
	// The header: the workspace pill, Dashboard ↗ and the gear; under it,
	// a change of workspace waiting in the browser, or why it failed.
	ui::WorkspaceButton *workspaceButton;
	QToolButton *dashboardLink;
	ui::IconButton *settingsGear;
	QWidget *workspaceStatusBox;
	ui::Callout *workspaceStatus;
	// The saved workspace whose key is being checked before switching.
	QString switchingTo;
	// The note under the header offers Add workspace… (a saved key that
	// VocalStack refused).
	bool workspaceErrorOffersAdd = false;
	class AuthPanel *authPanel = nullptr;

	// Each broadcast as listed, by id, in the list's order.
	QHash<QString, QJsonObject> broadcastObjects;
	QStringList broadcastOrder;
	QString shareHost;
	qint64 broadcastsLoadedAt = 0;
	// The broadcast whose defaults the dock last took, and the list as last
	// shown (ids and names), so a reload changes neither for nothing.
	QString appliedBroadcastId, broadcastsShown;
	bool broadcastsFailed = false;
	// The languages a broadcast can be spoken in: (name, code), sorted.
	QList<QPair<QString, QString>> spokenLanguages;
	// The languages captions and subtitles can be translated into.
	QList<QPair<QString, QString>> translationLanguages;
	StreamCaptions *streamCaptions;
	RecordingSubtitles *subtitles;

	// Signed out.
	QPushButton *signInButton;
	// Continue with Google, Apple, Microsoft, GitHub.
	class SocialButtons *socialButtons;
	QString signInWaiting;
	QToolButton *cancelSignIn, *keyToggle = nullptr;
	QWidget *keyRow = nullptr, *signedOutContent = nullptr;
	void fitKeyToggle();
	QLineEdit *keyEdit;
	QLabel *signInStatus;
	QTimer *signInSpin;
	int signInFrame = 0;

	// Main page.
	ui::ReloadingCombo *broadcastBox;
	// The spoken language: one language, or Auto detect.
	ui::SpokenChoice *spokenChoice;
	void settleSpoken();
	void showSpoken();
	QString oneLanguage() const;
	// `byHand`: the person chose it (it then holds until the next
	// transcription finishes), not the last language VocalStack said.
	void chooseSpoken(const QString &lang, bool byHand = true);
	LastLanguage lastLanguage;
	bool lastLanguagePending = false, pendingAfterEnd = false, pendingLastTry = false;
	QJsonValue pendingLastLanguage;
	void followLastLanguage(const QJsonValue &value, bool afterEnd, bool lastTry);
	void lookAfterEnd(bool lastTry);
	ui::Segmented *sendSwitch;
	QPushButton *editBroadcastButton;
	QToolButton *copyBroadcastButton, *broadcastAction;
	QWidget *spokenBlock, *sendBlock, *audioBlock, *inputBlock;
	ui::ReloadingCombo *audioTrackBox;
	// Closed captions' Translate: the language they carry in OBS's stream.
	ui::LanguageChip *streamLangBox;
	// The viewer link's Translate: its languages. What a viewer link is, is
	// said on hover.
	ui::LanguageChip *linkBox;
	// Which link it is follows the BROADCAST panel: the chosen broadcast's,
	// or with none this stream's own (src/caption-plan.hpp LinkPick).
	void applyLinkPick(const LinkPick &pick, bool onLink);
	QLabel *liveSummary;
	// The main page's scrolling part, and the Last transcript panel's
	// buttons in it, in the words their width has room for (fitTranscript).
	QScrollArea *mainPage = nullptr;
	QWidget *transcriptActions = nullptr;
	QBoxLayout *transcriptButtons;
	void fitTranscript();
	qint64 lastDurationS = -1;
	// The transcription that ended since OBS started, until ✕ or the next
	// Start: what Last transcript is shown for, never one from before.
	QString justEnded;
	QWidget *transcriptHead;
	ui::ElidedLabel *broadcastLink;
	// Pinned at the bottom: how it starts (by hand or with OBS), Start or
	// where it is, and Stop; under that row, the dock's notes.
	StartPanel *startPanel;
	QPushButton *openButton, *copyLinkButton, *youtubeButton;
	QLabel *idleStatus;
	MetadataPanel *metadataPanel = nullptr;
	int broadcastsAsk = 0; // the broadcast list asked for last
	QWidget *transcriptBlock;
	QLabel *transcriptEyebrow;
	// The card under Stop for while captions run: kept hidden, its facts
	// shown by the start row and the OUTPUT panel's rows.
	QWidget *liveCard;
	QLabel *liveDot, *liveWord, *liveClock, *liveListeners, *liveStatus;
	// Right of SPOKEN LANGUAGE while live on Auto detect: "Heard 🇫🇷 French
	// +1", the language heard; empty otherwise, its line always there.
	ui::ElidedLabel *heardLabel;
	QVariantAnimation *heardFlash;
	HeardLanguages heard;
	// Captions: in the video (a VocalStack Captions source in the program
	// scene), the viewer's CC button.
	QLabel *viewersVideo, *viewersCc;
	// At the end of Closed captions' options: what needs doing for viewers
	// to get them, if anything.
	ui::NoteMark *ccMark = nullptr;
	void showCcNote();
	// OBS has finished loading: its streaming service is there to be read
	// (showCcNote names it).
	bool obsLoaded = false;
	// The CC button's language and the link's (src/caption-plan.hpp): what
	// they come to, their pickers and chips, and everything that follows
	// from them.
	CcChoice ccChoice() const;
	CcChoice ccChoiceOn(const CcChoice &off) const;
	CaptionPlan captionPlan() const;
	void openCcPicker();
	ui::LanguagePickerSetup ccPickerSetup() const;
	QPointer<QDialog> ccPicker;
	void openLinkPicker();
	ui::LanguagePickerSetup linkPickerSetup() const;
	QPointer<QDialog> linkPicker;
	void saveCcChoice(const CcChoice &c, bool forLink = false);
	// The spoken language's picker, for the dock's choice or the broadcast
	// editor's (`spokenPickerFor`).
	void openSpokenPicker(ui::SpokenChoice *choice, const std::function<void(const QString &)> &done);
	QWidget *spokenInfo(ui::SpokenChoice *choice, bool broadcast);
	QWidget *speakersInfo();
	ui::LanguagePickerSetup spokenPickerSetup() const;
	QPointer<QDialog> spokenPicker;
	ui::SpokenChoice *spokenPickerFor = nullptr;
	bool linkWanted(const CaptionPlan &plan) const;
	void createStreamLink();
	void showCcChoice();
	void applyCcLanguages();
	QString languageName(const QString &code) const;
	// At the end of the Viewer link row's options, Copy and ↗ for the link
	// (`shownLink`; empty: none yet): the broadcast's when one is chosen,
	// else the live transcription's, made at Start; or the mark that says it
	// could not be made. Under them, with a broadcast's link
	// (src/stream-link.hpp): how many have it open (-1: not known), and
	// whether its QR code (VocalStack Broadcast Link) is in the scene.
	ui::OptionsLine *linkOptions = nullptr;
	ui::NoteMark *linkMark = nullptr;
	QToolButton *linkCopy = nullptr, *linkOpen = nullptr;
	QString shownLink;
	ui::StreamLinkOffer *linkOffer = nullptr;
	int linkViewers = -1;
	bool linkInProgram = false;
	QLabel *viewersLinkName;
	ui::LinkLine *viewersLink;
	// The link made for the transcription `linkFor`; being made; why not.
	QString linkUrl, linkFor, linkError;
	bool linkMaking = false;
	QString broadcastUrl() const;
	void showStreamLink();
	void makeStreamLink(const QString &transcriptionId);
	QTimer *sceneCheck;
	bool captionsInProgram = false, sceneChecked = false;
	void checkCaptionScenes();
	void showViewersSee();
	// The rows of OUTPUT, the places captions go: each a switch and, under
	// its name, what it is set to (a box that is always there, greyed out
	// while the switch is off: a switch moves nothing). On video follows the program scene (the captions in it and
	// showing; the item there with its eye off is shown again rather than
	// a second added) and its switch puts them there or hides them. Closed
	// captions' switch stands for a Default CC other than none; the
	// language they had is kept in the settings while they are off. The
	// viewer link's stands for this stream's link with languages chosen
	// for it (or a chosen broadcast's, which is there while the broadcast
	// is chosen). No row's switch is changed by another row.
	ui::Switch *onVideoSwitch = nullptr, *ccSwitch = nullptr, *linkSwitch = nullptr;
	QWidget *onVideoBox = nullptr, *ccBox = nullptr, *linkRowBox = nullptr;
	ui::OptionsLine *onVideoOptions = nullptr;
	QLabel *ccName = nullptr;
	bool captionsHiddenInProgram = false;
	void showOnVideo();
	void fitOnVideo();
	void setOnVideo(bool on);
	void setClosedCaptions(bool on);
	void setViewerLink(bool on);
	// The first Start of an install that never had the captions on the
	// video puts them there (src/caption-plan.hpp).
	void placeCaptionsAtFirstStart();
	void markCaptionsPlaced();
	// Captions started by hand are running: from now on they start and stop
	// with OBS as the switch says, which is there to see from now on
	// (src/start-view.hpp follows).
	void markStartedByHand();
	// On video's Translate: the language chosen (the sources keep it, a
	// source added takes it; saved as settings.captionLanguage) apart from
	// what VocalStack allows this transcription.
	ui::LanguageChip *translateBox = nullptr;
	TranslateState translate;
	QString translateDescription;
	void applyTranslate(TranslateEvent ev, const QString &lang = QString());
	void fillTranslateBox();
	QStringList translateQuickPicks() const;
	void openTranslatePicker();
	ui::LanguagePickerSetup translatePickerSetup() const;
	QPointer<QDialog> translatePicker;
	void showTranslate();
	void chooseTranslation(const QString &lang);

	// The cut at the plan's longest session, in the live card.
	ui::Callout *cutoffCallout;
	ui::FitButton *cutoffButton;
	QString cutoffLink;
	void showCutoff();
	// Why the last transcription stopped at the cut, under Start until the
	// next Start or its ✕ (kept in the settings across OBS restarts).
	ui::Callout *endCallout;
	ui::FitButton *endButton;
	void onCut(const CutoffText &t);
	void showEndNotice();
	void clearEndNotice();
	// VocalStack suspended the account: a callout under Start until the
	// next Start, and once a message over OBS.
	ui::Callout *suspendedCallout;
	QPointer<QWidget> suspendedBox;
	void onSuspended(const Suspension &why);
	void contactSupport();
	void followCutLink(const QString &link);
	// The workspace's credit (src/credit.hpp), from GET /v1/billing: read
	// at sign-in, at Start, when captions stop, with each of VocalStack's
	// billing passes while they run and, once one of its buttons opened the
	// Dashboard, every few seconds until credit arrives. Its callout is one
	// of the notes under Start: before Start when the credit would not
	// cover a session, amber then red (as the row over it) when captions
	// are about to stop for it, and after VocalStack stopped them. In the
	// dock only, never in the stream.
	Credit credit;
	// The key `credit` was read with: another key's is not said.
	QString creditKey;
	ui::Callout *creditCallout = nullptr;
	QWidget *creditButtons = nullptr;
	QPushButton *creditAdd = nullptr, *creditPremium = nullptr, *creditTalk = nullptr, *creditBilling = nullptr,
		    *creditKeys = nullptr;
	QTimer *creditPoll = nullptr;
	// A button opened the Dashboard: read every few seconds until then
	// (ms since the epoch; 0: not).
	qint64 creditFastUntil = 0;
	// The reads of GET /v1/billing, numbered as asked, and the last whose
	// answer was taken (a balance, or that it may not be read): one that
	// comes after a later read's is dropped.
	quint64 creditAsked = 0, creditTaken = 0;
	// A note about the credit shows before Start: read on with, as while
	// captions run.
	bool creditIdleNote = false;
	// The note dismissed with its ✕, until the rule says another.
	CreditText::Kind creditDismissed = CreditText::Kind::None;
	// What is shown; how loud the warning was that OBS's window last asked
	// attention for (0 none, 1 amber, 2 red); and the buttons under it.
	CreditText creditShown;
	int creditRank = 0, creditButtonsShown = -1;
	// The box on OBS's window, were CREDIT_WARNING_EXTRA to ask for one.
	QPointer<QWidget> creditBox;
	void showCredit();
	void scheduleCredit();
	void followCreditButton(CreditText::Button button);
	void creditAttention(const CreditText &t);
	// The chosen audio track's level, idle (under Audio track) and live
	// (in the live card): read while the dock is on screen and signed in.
	TrackReader *trackReader = nullptr;
	TrackMeterBar *meterBar, *liveMeterBar;
	QLabel *meterLine, *liveMeterLine;
	QToolButton *advMenuButton;
	QToolButton *changeTrackButton;
	ui::Disclosure *moreCaptionsButton;
	QWidget *moreCaptions;
	QVBoxLayout *moreBody = nullptr;
	void fitMoreCaptions();
	QHash<QString, QString> languageFlags; // by code, from /v1/languages
	QWidget *trackRowWidget;
	bool trackOpen = false;
	void setTrackOpen(bool open);
	// OBS's Advanced Audio Properties action, found once.
	QPointer<QAction> advAudioAction;
	bool advAudioLooked = false;
	// OBS is exiting: the meter must not read the audio again.
	bool shuttingDown = false;
	// How the session running (or the last one) was started: startSession.
	bool startByHand = false;
	void readTrack();
	void showMeter();

	// Sample: a sample line in every VocalStack Captions source, for a
	// minute, to place the box for free. Beside it on the
	// On video row, Style: OBS's Properties for the source in the scene.
	QToolButton *styleButton = nullptr;
	QToolButton *sampleButton = nullptr;
	bool sampleOn = false;
	QTimer *sampleTimer;
	void setSample(bool on);
	TranscriptPanel *transcriptPanel = nullptr;
	QTimer *liveTick;
	QElapsedTimer liveSince;
	Session::Level liveLevel = Session::Level::Ok;
	int liveTicks = 0;
	QVBoxLayout *noticesBox;
	QWidget *scriptBlock;
	QVBoxLayout *scriptRows, *scriptFoot;
	// Three scripts show at a time; more scroll, with a hint saying how
	// many and where.
	class QScrollArea *scriptScroll;
	QLabel *scriptCount, *scriptHint;
	void updateScriptHint();
	QList<QJsonObject> scripts;
	// The broadcast the scripts are for; the script picked ("" for none),
	// and whether the person picked it (else the default is kept fresh).
	QString scriptsFor, chosenScript;
	bool scriptPicked = false;
	QStringList dismissedNotices;
	QStringList currentNotices;

	// The update notice at the foot.
	ui::Callout *updateCallout;
	QPushButton *updateButton;
	QTimer *updateSpin;
	int updateSpinFrame = 0;
	QString updateNoticeText, updateDismissed;
	// "Update now" was clicked: the update installs once nothing is being
	// transcribed, even with automatic updates off.
	bool updateWanted = false;
	// Restart OBS, under the notice once the update is installed (macOS and
	// Linux). Clicked: OBS was asked to quit and starts again when it does;
	// the wish lapses when OBS is still open half a minute later.
	QPushButton *restartButton;
	QTimer *restartLapse;
	bool restartWanted = false;

	// Settings page.
	QLineEdit *nameEdit;
	ui::Segmented *speakersSwitch;
	ui::Switch *lockBox, *autoUpdateBox;
	ui::FitButton *checkUpdatesButton;
	QLabel *checkUpdatesResult, *settingsAccount, *settingsLiveNote;
	QPushButton *signOutButton;
	// The plan (settings.plan) from /v1/billing, when this sign-in may read
	// billing; a pasted key shows API KEY in its place.
	void refreshPlan();
	// Settings → Support, and its dot (the entry; the gear has a badge).
	SupportPanel *support;
	QLabel *supportNote, *supportDot;
	void showSupportUnread(int count);
	QComboBox *subtitleLangBox;
	ui::Segmented *subtitlesSwitch;
	void showMoreCaptions();
	QLabel *signOutNote;
	// "Check for updates" was clicked: its answer shows under it.
	bool checkWanted = false;

	// The broadcast editor.
	QString editingId, editingOrigCode;
	bool editCodeTouched = false, editWasPrivate = false, editDirty = false;
	QWidget *edPasswordBlock;
	QToolButton *edPasswordShow;
	QLabel *edLinkEyebrow;
	QLabel *edTitle, *edSubtitle, *edLinkNote, *edAccessNote, *edLabelsNote, *edError;
	ui::ElidedLabel *edLinkPrefix;
	QLineEdit *edName, *edCode, *edPassword;
	ui::Segmented *edAccess, *edLabels;
	ui::SpokenChoice *edSpoken;
	QPushButton *edSave;
};
