#include "auth-panel.hpp"

#include "api.hpp"
#include "ui.hpp"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

using ui::GAP_FIELD;
using ui::GAP_LABEL;

static const char *const TERMS_URL = "https://vocalstack.com/terms";
static const char *const PRIVACY_URL = "https://vocalstack.com/privacy";

static QString link(const QWidget *w, const QString &href, const QString &text)
{
	return QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:none;\">%3</a>")
		.arg(href.toHtmlEscaped(), ui::Theme::of(w).brand, text.toHtmlEscaped());
}

static bool looks_like_email(const QString &s)
{
	static const QRegularExpression re(QStringLiteral("^[^@\\s]+@[^@\\s]+\\.[^@\\s]+$"));
	return re.match(s.trimmed()).hasMatch();
}

static QLineEdit *field_edit(const QString &placeholder, bool secret = false)
{
	auto *e = new QLineEdit;
	e->setPlaceholderText(placeholder);
	if (secret)
		e->setEchoMode(QLineEdit::Password);
	return e;
}

AuthPanel::AuthPanel(Api *a, const QString &deviceId, QWidget *parent) : QWidget(parent)
{
	auth = new NativeAuth(
		[a](const QString &method, const QString &path, const QString &bearer, const QJsonObject &body,
		    NativeAuth::Done done) { a->appCall(method, path, bearer, body, std::move(done)); },
		deviceId, this);

	auto *v = new QVBoxLayout(this);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(GAP_LABEL);
	panes = new QStackedWidget;
	panes->addWidget(buildForms());
	panes->addWidget(buildVerify());
	panes->addWidget(buildTerms());
	panes->addWidget(buildWorkspaces());
	v->addWidget(panes);
	status = new QLabel;
	status->setWordWrap(true);
	status->hide();
	v->addWidget(status);

	connect(auth, &NativeAuth::verifyNeeded, this, [this](const QString &email) {
		setBusy(false);
		inPassword->clear();
		upPassword->clear();
		codeSent->setText(tr("We emailed a code to %1. Enter it here to finish.").arg(email));
		codeEdit->clear();
		setPane(Verify);
		codeEdit->setFocus();
	});
	connect(auth, &NativeAuth::termsNeeded, this, [this]() {
		setBusy(false);
		inPassword->clear();
		setPane(Terms);
	});
	connect(auth, &NativeAuth::workspacesNeeded, this, [this](const QList<Workspace> &list) {
		setBusy(false);
		inPassword->clear();
		showWorkspaceChoice(list);
	});
	connect(auth, &NativeAuth::done, this, [this](const QString &key, const QString &account, const Workspace &w) {
		setBusy(false);
		reset();
		emit signedIn(key, account, w);
	});
	connect(auth, &NativeAuth::failed, this, [this](const QString &message) {
		setBusy(false);
		say(message, "error");
	});
	connect(auth, &NativeAuth::resetSent, this, [this](const QString &email) {
		setBusy(false);
		say(tr("If %1 has an account, a link to set a new password is on its way.").arg(email), "");
	});
}

// Sign in | Create account, as the other choices in the dock are made.
QWidget *AuthPanel::buildForms()
{
	auto *w = new QWidget;
	auto *v = new QVBoxLayout(w);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(GAP_FIELD);
	modeSwitch = new ui::Segmented;
	modeSwitch->addOption(tr("Sign in"), "in");
	modeSwitch->addOption(tr("Create account"), "up");
	modeSwitch->setValue("in");
	connect(modeSwitch, &ui::Segmented::changed, this, [this](const QVariant &value) {
		const bool up = value.toString() == QLatin1String("up");
		signInForm->setVisible(!up);
		createForm->setVisible(up);
		status->hide();
		(up ? upName : inEmail)->setFocus();
	});
	v->addWidget(modeSwitch);

	// Sign in.
	signInForm = new QWidget;
	auto *iv = new QVBoxLayout(signInForm);
	iv->setContentsMargins(0, 0, 0, 0);
	iv->setSpacing(GAP_FIELD);
	inEmail = field_edit(tr("you@example.com"));
	inPassword = field_edit(tr("Password"), true);
	ui::field(iv, tr("Email"), inEmail);
	ui::field(iv, tr("Password"), inPassword);
	connect(inEmail, &QLineEdit::returnPressed, this, [this]() { inPassword->setFocus(); });
	connect(inPassword, &QLineEdit::returnPressed, this, &AuthPanel::submitSignIn);
	signInSubmit = new QPushButton(tr("Sign in"));
	signInSubmit->setProperty("role", "primary");
	connect(signInSubmit, &QPushButton::clicked, this, &AuthPanel::submitSignIn);
	iv->addWidget(signInSubmit);
	forgotButton = ui::linkButton(tr("Forgot password?"));
	connect(forgotButton, &QToolButton::clicked, this, [this]() {
		if (!looks_like_email(inEmail->text())) {
			say(tr("Enter your email above, then choose Forgot password."), "warn");
			inEmail->setFocus();
			return;
		}
		setBusy(true);
		auth->resetPassword(inEmail->text());
	});
	iv->addWidget(forgotButton, 0, Qt::AlignLeft);
	v->addWidget(signInForm);

	// Create account.
	createForm = new QWidget;
	auto *cv = new QVBoxLayout(createForm);
	cv->setContentsMargins(0, 0, 0, 0);
	cv->setSpacing(GAP_FIELD);
	upName = field_edit(tr("Your name"));
	upEmail = field_edit(tr("you@example.com"));
	upPassword = field_edit(tr("At least %1 characters").arg(NativeAuth::MIN_PASSWORD), true);
	ui::field(cv, tr("Name"), upName);
	ui::field(cv, tr("Email"), upEmail);
	passwordNote = ui::muted();
	passwordNote->hide();
	ui::field(cv, tr("Password"), upPassword, passwordNote);
	auto *termsRow = new QHBoxLayout;
	termsRow->setSpacing(8);
	upTerms = new QCheckBox;
	upTerms->setAccessibleName(tr("I agree to the Terms and the Privacy Policy"));
	auto *termsText = ui::muted();
	termsText->setTextFormat(Qt::RichText);
	termsText->setOpenExternalLinks(true);
	termsText->setText(tr("I agree to the %1 and the %2.")
				   .arg(link(this, TERMS_URL, tr("Terms")), link(this, PRIVACY_URL, tr("Privacy Policy"))));
	termsRow->addWidget(upTerms, 0, Qt::AlignTop);
	termsRow->addWidget(termsText, 1);
	cv->addLayout(termsRow);
	createSubmit = new ui::FitButton({tr("Create account")});
	createSubmit->setProperty("role", "primary");
	connect(createSubmit, &QPushButton::clicked, this, &AuthPanel::submitCreate);
	cv->addWidget(createSubmit);
	for (QLineEdit *e : {upName, upEmail, upPassword})
		connect(e, &QLineEdit::textChanged, this, &AuthPanel::updateCreateEnabled);
	connect(upPassword, &QLineEdit::returnPressed, this, &AuthPanel::submitCreate);
	connect(upTerms, &QCheckBox::toggled, this, &AuthPanel::updateCreateEnabled);
	createForm->hide();
	v->addWidget(createForm);
	updateCreateEnabled();
	return w;
}

QWidget *AuthPanel::buildVerify()
{
	auto *w = new QWidget;
	auto *v = new QVBoxLayout(w);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(GAP_FIELD);
	v->addWidget(ui::title(tr("Check your email")));
	codeSent = ui::muted();
	codeSent->setWordWrap(true);
	v->addWidget(codeSent);
	codeEdit = field_edit(tr("123456"));
	codeEdit->setInputMethodHints(Qt::ImhDigitsOnly);
	ui::field(v, tr("Code"), codeEdit);
	connect(codeEdit, &QLineEdit::returnPressed, this, &AuthPanel::submitCode);
	codeSubmit = new QPushButton(tr("Verify"));
	codeSubmit->setProperty("role", "primary");
	connect(codeSubmit, &QPushButton::clicked, this, &AuthPanel::submitCode);
	v->addWidget(codeSubmit);
	auto *back = ui::linkButton(tr("Use a different email"));
	connect(back, &QToolButton::clicked, this, [this]() { reset(); });
	v->addWidget(back, 0, Qt::AlignLeft);
	ui::fitLink(back, {tr("Use a different email"), tr("Different email")}, w);
	return w;
}

QWidget *AuthPanel::buildTerms()
{
	auto *w = new QWidget;
	auto *v = new QVBoxLayout(w);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(GAP_FIELD);
	v->addWidget(ui::title(tr("Our Terms have changed")));
	auto *text = ui::muted();
	text->setWordWrap(true);
	text->setTextFormat(Qt::RichText);
	text->setOpenExternalLinks(true);
	text->setText(tr("Read the updated %1 and %2, then accept them to continue.")
			      .arg(link(this, TERMS_URL, tr("Terms")), link(this, PRIVACY_URL, tr("Privacy Policy"))));
	v->addWidget(text);
	// In a dock too narrow for its words: Accept.
	termsSubmit = new ui::FitButton({tr("Accept and continue"), tr("Accept")});
	termsSubmit->setProperty("role", "primary");
	connect(termsSubmit, &QPushButton::clicked, this, [this]() {
		setBusy(true, termsSubmit, tr("Accepting…"));
		auth->acceptTerms();
	});
	v->addWidget(termsSubmit);
	auto *cancel = ui::linkButton(tr("Cancel"));
	connect(cancel, &QToolButton::clicked, this, [this]() { reset(); });
	v->addWidget(cancel, 0, Qt::AlignLeft);
	return w;
}

QWidget *AuthPanel::buildWorkspaces()
{
	auto *w = new QWidget;
	auto *v = new QVBoxLayout(w);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(GAP_FIELD);
	v->addWidget(ui::title(tr("Choose a workspace")));
	v->addWidget(ui::muted(tr("OBS transcribes in the workspace you choose. You can change it later from the "
				  "workspace menu at the top of the dock.")));
	workspaceRows = new QVBoxLayout;
	workspaceRows->setSpacing(8);
	v->addLayout(workspaceRows);
	auto *cancel = ui::linkButton(tr("Cancel"));
	connect(cancel, &QToolButton::clicked, this, [this]() { reset(); });
	v->addWidget(cancel, 0, Qt::AlignLeft);
	return w;
}

void AuthPanel::showWorkspaceChoice(const QList<Workspace> &workspaces)
{
	while (QLayoutItem *item = workspaceRows->takeAt(0)) {
		delete item->widget();
		delete item;
	}
	for (const Workspace &w : workspaces) {
		auto *b = new QPushButton(w.personal && w.name.isEmpty() ? tr("Personal") : w.name);
		b->setProperty("role", "secondary");
		const QString id = w.id;
		connect(b, &QPushButton::clicked, this, [this, b, id]() {
			setBusy(true, b, tr("Signing in…"));
			auth->chooseWorkspace(id);
		});
		workspaceRows->addWidget(b);
	}
	setPane(Workspaces);
}

void AuthPanel::setPane(Pane p)
{
	status->hide();
	panes->setCurrentIndex(p);
	emit formsShown(p == Forms);
}

void AuthPanel::say(const QString &text, const char *level)
{
	status->setText(text);
	status->setProperty("level", level);
	ui::repolish(status);
	status->setVisible(!text.isEmpty());
}

void AuthPanel::setBusy(bool on, QPushButton *button, const QString &busyText, const QString &busyBrief)
{
	// A button that fits its words to its width says the busy ones the same
	// way, and takes its own back after.
	if (busyButton) {
		if (auto *fitted = qobject_cast<ui::FitButton *>(busyButton))
			fitted->setForms(busyForms);
		else
			busyButton->setText(busyRestore);
		busyButton = nullptr;
	}
	if (on && button) {
		busyButton = button;
		if (auto *fitted = qobject_cast<ui::FitButton *>(button)) {
			busyForms = fitted->words();
			fitted->setForms(busyBrief.isEmpty() ? QStringList{busyText} : QStringList{busyText, busyBrief});
		} else {
			busyRestore = button->text();
			button->setText(busyText);
		}
	}
	if (on)
		status->hide();
	for (QWidget *w : {static_cast<QWidget *>(signInSubmit), static_cast<QWidget *>(codeSubmit),
			   static_cast<QWidget *>(termsSubmit), static_cast<QWidget *>(forgotButton),
			   static_cast<QWidget *>(modeSwitch)})
		w->setEnabled(!on);
	if (!on)
		updateCreateEnabled();
	else
		createSubmit->setEnabled(false);
}

void AuthPanel::submitSignIn()
{
	if (auth->busy())
		return;
	if (!looks_like_email(inEmail->text()) || inPassword->text().isEmpty()) {
		say(tr("Enter your email and password."), "warn");
		return;
	}
	setBusy(true, signInSubmit, tr("Signing in…"));
	const QString password = inPassword->text();
	inPassword->clear();
	auth->signIn(inEmail->text(), password);
}

void AuthPanel::submitCreate()
{
	if (auth->busy() || !createSubmit->isEnabled())
		return;
	setBusy(true, createSubmit, tr("Creating your account…"), tr("Creating…"));
	const QString password = upPassword->text();
	upPassword->clear();
	auth->signUp(upName->text(), upEmail->text(), password);
}

void AuthPanel::submitCode()
{
	if (auth->busy())
		return;
	if (codeEdit->text().trimmed().isEmpty()) {
		say(tr("Enter the code from the email."), "warn");
		return;
	}
	setBusy(true, codeSubmit, tr("Verifying…"));
	auth->verify(codeEdit->text());
}

void AuthPanel::updateCreateEnabled()
{
	const int length = upPassword->text().size();
	const bool shortPassword = length > 0 && length < NativeAuth::MIN_PASSWORD;
	passwordNote->setText(shortPassword ? tr("At least %1 characters.").arg(NativeAuth::MIN_PASSWORD) : QString());
	passwordNote->setVisible(shortPassword);
	createSubmit->setEnabled(!auth->busy() && !upName->text().trimmed().isEmpty() &&
				 looks_like_email(upEmail->text()) && length >= NativeAuth::MIN_PASSWORD &&
				 upTerms->isChecked());
}

void AuthPanel::reset()
{
	auth->cancel();
	setBusy(false);
	inPassword->clear();
	upPassword->clear();
	codeEdit->clear();
	upTerms->setChecked(false);
	setPane(Forms);
}

void AuthPanel::showCreate()
{
	reset();
	modeSwitch->setValue("up");
	signInForm->hide();
	createForm->show();
}
