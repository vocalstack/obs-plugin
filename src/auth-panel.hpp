#pragma once

#include "native-auth.hpp"

#include <QWidget>

class Api;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;
namespace ui {
class Segmented;
}

// Sign in or create an account in the dock itself (NativeAuth): Sign in |
// Create account, then the emailed code, updated Terms or a workspace to
// choose when the API asks. The password is cleared from its field as soon
// as it is sent, and whenever the panel is reset.
class AuthPanel : public QWidget {
	Q_OBJECT

public:
	AuthPanel(Api *api, const QString &deviceId, QWidget *parent = nullptr);

	// Back to the first form, empty: after a sign-in, a sign-out, Cancel.
	void reset();
	// Create account first (a "No account?" link elsewhere).
	void showCreate();

signals:
	void signedIn(const QString &key, const QString &account, const Workspace &workspace);
	// The Sign in | Create account forms show (true), or the code, the
	// Terms or a workspace to choose instead.
	void formsShown(bool shown);

private:
	enum Pane { Forms, Verify, Terms, Workspaces };

	QWidget *buildForms();
	QWidget *buildVerify();
	QWidget *buildTerms();
	QWidget *buildWorkspaces();
	void setPane(Pane p);
	// `busyBrief`: the same in fewer words, for a narrow dock.
	void setBusy(bool on, QPushButton *button = nullptr, const QString &busyText = QString(),
		     const QString &busyBrief = QString());
	void say(const QString &text, const char *level);
	void submitSignIn();
	void submitCreate();
	void submitCode();
	void updateCreateEnabled();
	void showWorkspaceChoice(const QList<Workspace> &workspaces);

	NativeAuth *auth;
	QStackedWidget *panes;
	ui::Segmented *modeSwitch;
	QWidget *signInForm, *createForm;
	QLineEdit *inEmail, *inPassword;
	QLineEdit *upName, *upEmail, *upPassword;
	QCheckBox *upTerms;
	QPushButton *signInSubmit, *createSubmit, *codeSubmit, *termsSubmit;
	QToolButton *forgotButton;
	QLabel *passwordNote;
	QLabel *codeSent;
	QLineEdit *codeEdit;
	QVBoxLayout *workspaceRows;
	// Under whichever pane shows: what went wrong, or what was sent.
	QLabel *status;
	QPushButton *busyButton = nullptr;
	QString busyRestore;
	QStringList busyForms;
};
