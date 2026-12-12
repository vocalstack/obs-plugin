#pragma once

#include "websocket.hpp"

#include <QJsonArray>
#include <QJsonObject>
#include <QTimer>
#include <QWidget>

class Api;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;

// Support, as the Chrome extension and the Dashboard's Support page have it:
// your requests (newest first, closed ones last), a new request (subject and
// message), and a request's thread with a reply box and Close. Reached from
// Settings → Support. Requests are /v1/support/tickets with the dock's key.
//
// The account socket (GET /v1/events) says when the workspace's requests
// changed (`support.changed`: support answered, a request was opened, read
// or closed elsewhere); the list, the open request and the unread count are
// read again then. Nothing polls.
class SupportPanel : public QWidget {
	Q_OBJECT

public:
	explicit SupportPanel(Api *api, QWidget *parent = nullptr);

	// Signed in (the socket opens, the unread count is read) or out.
	void setActive(bool on);
	// Shown from Settings: the list, read again.
	void showList();
	int unread() const { return unreadCount; }

signals:
	// ‹ Settings.
	void back();
	// Requests with an answer not read yet.
	void unreadChanged(int count);

private:
	enum Pane { List, New, Thread };

	QWidget *buildList();
	QWidget *buildNew();
	QWidget *buildThread();
	void setPane(Pane p);
	void goBack();

	void loadList();
	void showTickets();
	void openThread(const QString &id);
	void loadThread();
	void showThread();
	void sendNew();
	void sendReply();
	void closeTicket();
	void changed();
	void openSocket();

	Api *api;
	bool active = false;
	int unreadCount = 0;

	QToolButton *backButton;
	QStackedWidget *panes;

	// The list.
	QLabel *listEyebrow, *listError;
	QToolButton *listRetry;
	QWidget *emptyState;
	QVBoxLayout *rows;
	QJsonArray tickets;
	bool listLoaded = false;

	// A new request.
	QLineEdit *subjectEdit;
	QPlainTextEdit *messageEdit;
	QLabel *newError;
	QPushButton *sendNewButton;
	bool sendingNew = false;

	// A request's thread.
	QString threadId;
	QJsonObject thread;
	QLabel *threadEyebrow, *threadSubject, *threadMeta, *threadStatus, *threadError, *threadSaid, *threadState;
	QPushButton *closeButton, *replyButton;
	QVBoxLayout *messages;
	QPlainTextEdit *replyEdit;
	QString busy; // "", "reply", "close"

	WebSocket socket;
	QTimer reopen;
};
