#include "support.hpp"

#include "api.hpp"
#include "counted.hpp"
#include "ui.hpp"

#include <plugin-support.h>

#include <QDateTime>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QShortcut>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <functional>

static const int SUBJECT_MAX = 150;
static const int MESSAGE_MAX = 4000;
// The account socket again after a close it did not ask for; at once after
// a restart (1012) or the day it lives (4002), within 1-3 s; not after too
// many sockets (4001) or a refused key (4003, 401) until Support is next
// opened.
static const int REOPEN_MS = 20000;

// The API's message, or ours for a few answers.
static QString error_text(int status, const QString &error)
{
	if (status == 429)
		return SupportPanel::tr("Too many requests. Please try again in a little while.");
	if (status == 404)
		return SupportPanel::tr("This request is not there. It may belong to another account.");
	if (status == 401)
		return SupportPanel::tr("Sign in to contact support.");
	return error.isEmpty() ? SupportPanel::tr("Support could not be reached (%1).").arg(status) : error;
}

// "now", "5m", "3h", "2d", else the date: the Dashboard's shortAgo.
static QString short_ago(const QString &iso)
{
	const QDateTime t = QDateTime::fromString(iso, Qt::ISODateWithMs);
	if (!t.isValid())
		return QString();
	const qint64 s = t.secsTo(QDateTime::currentDateTimeUtc());
	if (s < 60)
		return SupportPanel::tr("now");
	if (s < 3600)
		return SupportPanel::tr("%1m").arg(s / 60);
	if (s < 86400)
		return SupportPanel::tr("%1h").arg(s / 3600);
	if (s < 7 * 86400)
		return SupportPanel::tr("%1d").arg(s / 86400);
	return QLocale().toString(t.toLocalTime().date(), QStringLiteral("d MMM"));
}

static QString when_at(const QString &iso)
{
	const QDateTime t = QDateTime::fromString(iso, Qt::ISODateWithMs);
	return t.isValid() ? QLocale().toString(t.toLocalTime(), QStringLiteral("d MMM, HH:mm")) : QString();
}

// A request's state as a chip.
static void set_status(QLabel *chip, const QString &status)
{
	if (status == "waiting") {
		chip->setText(SupportPanel::tr("WAITING FOR YOU"));
		chip->setProperty("tone", "warn");
	} else if (status == "closed") {
		chip->setText(SupportPanel::tr("CLOSED"));
		chip->setProperty("tone", "mute");
	} else {
		chip->setText(SupportPanel::tr("OPEN"));
		chip->setProperty("tone", QVariant());
	}
	ui::repolish(chip);
}

static QLabel *chip(const QString &text = QString())
{
	auto *l = new QLabel(text);
	l->setProperty("role", "chip");
	l->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	return l;
}

static QLabel *unread_dot()
{
	auto *dot = new QLabel(QStringLiteral("●"));
	dot->setProperty("role", "dot");
	dot->setProperty("level", "live");
	dot->setAccessibleName(SupportPanel::tr("New reply"));
	return dot;
}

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

// A text box where Ctrl+Enter (⌘ Enter) sends.
static void send_on_ctrl_enter(QPlainTextEdit *edit, std::function<void()> send)
{
	for (const QKeySequence &k : {QKeySequence(Qt::CTRL | Qt::Key_Return), QKeySequence(Qt::CTRL | Qt::Key_Enter)})
		new QShortcut(k, edit, [send]() { send(); }, Qt::WidgetShortcut);
}

// A request in the list: clicked or Enter opens it.
class TicketRow : public QFrame {
public:
	explicit TicketRow(std::function<void()> open_) : open(std::move(open_))
	{
		setProperty("role", "ticketrow");
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::TabFocus);
	}

protected:
	void mouseReleaseEvent(QMouseEvent *e) override
	{
		if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint()))
			open();
	}
	void keyPressEvent(QKeyEvent *e) override
	{
		if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || e->key() == Qt::Key_Space)
			open();
		else
			QFrame::keyPressEvent(e);
	}

private:
	std::function<void()> open;
};

SupportPanel::SupportPanel(Api *api_, QWidget *parent) : QWidget(parent), api(api_)
{
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(ui::GAP_FIELD);
	backButton = ui::linkButton(tr("‹  Settings"));
	QFont bf = backButton->font();
	bf.setWeight(QFont::DemiBold);
	backButton->setFont(bf);
	backButton->setToolTip(tr("Back (Esc)"));
	connect(backButton, &QToolButton::clicked, this, &SupportPanel::goBack);
	outer->addWidget(backButton, 0, Qt::AlignLeft);
	new QShortcut(QKeySequence(Qt::Key_Escape), this, this, &SupportPanel::goBack, Qt::WidgetWithChildrenShortcut);

	panes = new QStackedWidget;
	panes->addWidget(scrolling(buildList()));
	panes->addWidget(scrolling(buildNew()));
	panes->addWidget(scrolling(buildThread()));
	outer->addWidget(panes, 1);

	reopen.setSingleShot(true);
	connect(&reopen, &QTimer::timeout, this, &SupportPanel::openSocket);
	connect(&socket, &WebSocket::textMessage, this, [this](const QString &text) {
		const QString type = QJsonDocument::fromJson(text.toUtf8()).object().value("type").toString();
		// Ready: anything missed while it was shut is read again too.
		if (type == "support.changed" || type == "events.ready")
			changed();
	});
	connect(&socket, &WebSocket::closed, this, [this](const QString &, int code) {
		// Too many sockets, a refused key (4003, or 401 at the handshake):
		// not again until Support is next opened.
		if (!active || code == 4001 || code == 4003 || socket.refusedStatus() == 401)
			return;
		// A restart or the day's end: soon, but not every dock at once.
		reopen.start(code == 1012 || code == 4002 ? 1000 + int(QRandomGenerator::global()->bounded(2000))
							  : REOPEN_MS);
	});
}

void SupportPanel::setActive(bool on)
{
	if (on == active)
		return;
	active = on;
	reopen.stop();
	socket.close();
	tickets = QJsonArray();
	listLoaded = false;
	threadId.clear();
	if (unreadCount) {
		unreadCount = 0;
		emit unreadChanged(0);
	}
	if (on)
		openSocket(); // its events.ready reads the list
	setPane(List);
}

void SupportPanel::openSocket()
{
	if (!active || socket.isOpen() || api->key().isEmpty())
		return;
	QUrl url(api->apiBase() + "/v1/events");
	url.setScheme(url.scheme() == "http" ? "ws" : "wss");
	socket.open(url, {{"Authorization", "Bearer " + api->key().toUtf8()},
			  {"User-Agent", QByteArray("vocalstack-obs/") + PLUGIN_VERSION}});
}

void SupportPanel::showList()
{
	setPane(List);
	loadList();
	// Closed for too many sockets or a refused key: try once more now.
	if (active && !socket.isOpen() && !reopen.isActive())
		openSocket();
}

void SupportPanel::changed()
{
	loadList();
	if (panes->currentIndex() == Thread && !threadId.isEmpty())
		loadThread();
}

void SupportPanel::setPane(Pane p)
{
	panes->setCurrentIndex(p);
	backButton->setText(p == List ? tr("‹  Settings") : tr("‹  Requests"));
	if (p == New)
		subjectEdit->setFocus();
}

void SupportPanel::goBack()
{
	if (panes->currentIndex() == List) {
		emit back();
		return;
	}
	threadId.clear();
	setPane(List);
	loadList();
}

// ---------------------------------------------------------------- the list

QWidget *SupportPanel::buildList()
{
	auto *content = new QWidget;
	auto *v = new QVBoxLayout(content);
	v->setContentsMargins(0, 0, 4, 0);
	v->setSpacing(ui::GAP_LABEL);
	v->addWidget(ui::title(tr("Support")));
	v->addSpacing(ui::GAP_FIELD - ui::GAP_LABEL);
	listEyebrow = ui::eyebrow(tr("Your requests"));
	v->addWidget(listEyebrow);

	auto *card = new ui::Card;
	auto *inner = new QWidget;
	auto *iv = new QVBoxLayout(inner);
	iv->setContentsMargins(0, 0, 0, 0);
	iv->setSpacing(0);

	auto *errorRow = new QHBoxLayout;
	listError = ui::muted();
	listError->setWordWrap(true);
	listError->setProperty("level", "error");
	listRetry = ui::linkButton(tr("Try again"));
	connect(listRetry, &QToolButton::clicked, this, &SupportPanel::loadList);
	errorRow->addWidget(listError, 1);
	errorRow->addWidget(listRetry, 0, Qt::AlignTop);
	iv->addLayout(errorRow);
	listError->hide();
	listRetry->hide();

	emptyState = new QWidget;
	auto *ev = new QVBoxLayout(emptyState);
	ev->setContentsMargins(0, 8, 0, 8);
	ev->setSpacing(4);
	auto *emptyHead = new QLabel(tr("No requests yet"));
	QFont hf = emptyHead->font();
	hf.setWeight(QFont::DemiBold);
	emptyHead->setFont(hf);
	ev->addWidget(emptyHead, 0, Qt::AlignHCenter);
	auto *emptyText = ui::muted(
		tr("Ask the team anything about your account, billing or a transcription. Replies arrive here and by email."));
	emptyText->setWordWrap(true);
	emptyText->setAlignment(Qt::AlignHCenter);
	ev->addWidget(emptyText);
	iv->addWidget(emptyState);
	emptyState->hide();

	rows = new QVBoxLayout;
	rows->setSpacing(2);
	iv->addLayout(rows);
	card->addRow(inner);
	v->addWidget(card);

	v->addSpacing(ui::GAP_FIELD - ui::GAP_LABEL);
	auto *newButton = new QPushButton(tr("+  New request"));
	newButton->setProperty("role", "primary");
	connect(newButton, &QPushButton::clicked, this, [this]() {
		newError->hide();
		setPane(New);
	});
	v->addWidget(newButton);
	v->addStretch(1);
	return content;
}

void SupportPanel::loadList()
{
	if (!active)
		return;
	api->get("/v1/support/tickets", [this](int status, const QJsonDocument &doc, const QString &error) {
		if (!active)
			return;
		if (!error.isEmpty()) {
			// The count stays as it was; the list says why, once shown.
			listError->setText(error_text(status, error));
			listError->setVisible(!listLoaded);
			listRetry->setVisible(!listLoaded);
			return;
		}
		listError->hide();
		listRetry->hide();
		tickets = doc.object().value("tickets").toArray();
		listLoaded = true;
		int n = 0;
		for (const QJsonValue t : tickets)
			n += t.toObject().value("unread").toBool() ? 1 : 0;
		if (n != unreadCount) {
			unreadCount = n;
			emit unreadChanged(n);
		}
		showTickets();
	});
}

static QString last_at(const QJsonObject &t)
{
	const QString at = t.value("lastMessage").toObject().value("at").toString();
	return at.isEmpty() ? t.value("updatedAt").toString() : at;
}

void SupportPanel::showTickets()
{
	while (QLayoutItem *item = rows->takeAt(0)) {
		delete item->widget();
		delete item;
	}
	QList<QJsonObject> sorted;
	for (const QJsonValue t : tickets)
		sorted << t.toObject();
	std::stable_sort(sorted.begin(), sorted.end(), [](const QJsonObject &a, const QJsonObject &b) {
		const bool ac = a.value("status").toString() == "closed", bc = b.value("status").toString() == "closed";
		if (ac != bc)
			return !ac;
		return last_at(a) > last_at(b);
	});
	int open = 0;
	for (const QJsonObject &t : sorted)
		open += t.value("status").toString() != "closed" ? 1 : 0;
	QString eyebrow = counted("1 request", "%n requests", int(sorted.size()));
	if (open)
		eyebrow += tr(" · %n open", nullptr, open);
	listEyebrow->setText(eyebrow.toUpper());
	emptyState->setVisible(sorted.isEmpty());

	for (const QJsonObject &t : sorted) {
		const QString id = t.value("id").toString();
		auto *row = new TicketRow([this, id]() { openThread(id); });
		auto *rv = new QVBoxLayout(row);
		rv->setContentsMargins(8, 8, 8, 8);
		rv->setSpacing(3);
		auto *top = new QHBoxLayout;
		top->setSpacing(6);
		auto *number = ui::muted(QStringLiteral("#%1").arg(t.value("number").toInteger()));
		top->addWidget(number);
		auto *subject = new ui::ElidedLabel;
		subject->setElideMode(Qt::ElideRight);
		subject->setFullText(t.value("subject").toString());
		const bool unread = t.value("unread").toBool();
		if (unread) {
			QFont f = subject->font();
			f.setWeight(QFont::Bold);
			subject->setFont(f);
		}
		top->addWidget(subject, 1);
		top->addWidget(ui::muted(short_ago(last_at(t))));
		if (unread)
			top->addWidget(unread_dot());
		rv->addLayout(top);
		auto *bottom = new QHBoxLayout;
		bottom->setSpacing(6);
		auto *preview = new ui::ElidedLabel;
		preview->setElideMode(Qt::ElideRight);
		preview->setProperty("role", "muted");
		const QJsonObject last = t.value("lastMessage").toObject();
		preview->setFullText(last.isEmpty() ? tr("No messages yet")
						    : (last.value("author").toString() == "support" ? tr("VocalStack: ")
												      : tr("You: ")) +
							      last.value("preview").toString().simplified());
		bottom->addWidget(preview, 1);
		auto *st = chip();
		set_status(st, t.value("status").toString());
		bottom->addWidget(st);
		rv->addLayout(bottom);
		rows->addWidget(row);
	}
}

// ---------------------------------------------------------------- a new request

QWidget *SupportPanel::buildNew()
{
	auto *content = new QWidget;
	auto *v = new QVBoxLayout(content);
	v->setContentsMargins(0, 0, 4, 0);
	v->setSpacing(ui::GAP_FIELD);
	auto *head = new QVBoxLayout;
	head->setSpacing(ui::GAP_LABEL);
	head->addWidget(ui::title(tr("New request")));
	auto *note = ui::muted(tr("The team replies here and by email, usually within a working day."));
	note->setWordWrap(true);
	head->addWidget(note);
	v->addLayout(head);

	subjectEdit = new QLineEdit;
	subjectEdit->setMaxLength(SUBJECT_MAX);
	subjectEdit->setPlaceholderText(tr("What is it about?"));
	ui::field(v, tr("Subject"), subjectEdit);
	messageEdit = new QPlainTextEdit;
	messageEdit->setPlaceholderText(tr("Tell us what happened. A link to the transcription or broadcast helps."));
	messageEdit->setMinimumHeight(140);
	ui::field(v, tr("Message"), messageEdit);
	send_on_ctrl_enter(messageEdit, [this]() { sendNew(); });

	newError = ui::muted();
	newError->setWordWrap(true);
	newError->setProperty("level", "error");
	newError->hide();
	v->addWidget(newError);

	// Side by side at the right, or one over the other in a dock too
	// narrow for both.
	auto *acts = new ui::FoldingRow;
	auto *cancel = new QPushButton(tr("Cancel"));
	cancel->setProperty("role", "secondary");
	connect(cancel, &QPushButton::clicked, this, [this]() { setPane(List); });
	acts->box()->addWidget(cancel, 1, Qt::AlignRight);
	acts->setRoom(cancel, ui::FoldingRow::HINT);
	acts->setFoldedSide(cancel, Qt::Alignment());
	sendNewButton = new QPushButton(tr("Send request"));
	sendNewButton->setProperty("role", "primary");
	connect(sendNewButton, &QPushButton::clicked, this, &SupportPanel::sendNew);
	acts->box()->addWidget(sendNewButton);
	acts->setRoom(sendNewButton, ui::FoldingRow::HINT);
	v->addWidget(acts);

	auto valid = [this]() {
		const QString s = subjectEdit->text().trimmed(), m = messageEdit->toPlainText().trimmed();
		sendNewButton->setEnabled(!sendingNew && !s.isEmpty() && !m.isEmpty() && m.size() <= MESSAGE_MAX);
	};
	connect(subjectEdit, &QLineEdit::textChanged, this, valid);
	connect(messageEdit, &QPlainTextEdit::textChanged, this, valid);
	valid();
	v->addStretch(1);
	return content;
}

void SupportPanel::sendNew()
{
	const QString s = subjectEdit->text().trimmed(), m = messageEdit->toPlainText().trimmed();
	if (sendingNew || s.isEmpty() || m.isEmpty() || m.size() > MESSAGE_MAX)
		return;
	sendingNew = true;
	sendNewButton->setEnabled(false);
	sendNewButton->setText(tr("Sending…"));
	newError->hide();
	const QJsonObject body{{"subject", s},
			       {"message", m},
			       {"source", "obs-plugin"},
			       {"version", QString::fromUtf8(PLUGIN_VERSION)},
			       {"lang", QLocale().name().replace('_', '-')}};
	const QString key = api->key();
	api->post("/v1/support/tickets", body, [this, key](int status, const QJsonDocument &doc, const QString &error) {
		sendingNew = false;
		sendNewButton->setText(tr("Send request"));
		sendNewButton->setEnabled(true);
		// Signed out, or into another workspace, meanwhile: not this list.
		if (!active || api->key() != key)
			return;
		if (!error.isEmpty()) {
			newError->setText(error_text(status, error));
			newError->show();
			return;
		}
		subjectEdit->clear();
		messageEdit->clear();
		const QString id = doc.object().value("id").toString();
		loadList();
		if (!id.isEmpty())
			openThread(id);
		else
			setPane(List);
	});
}

// ---------------------------------------------------------------- a thread

QWidget *SupportPanel::buildThread()
{
	auto *content = new QWidget;
	auto *v = new QVBoxLayout(content);
	v->setContentsMargins(0, 0, 4, 0);
	v->setSpacing(ui::GAP_FIELD);

	auto *head = new QHBoxLayout;
	head->setSpacing(12);
	auto *texts = new QVBoxLayout;
	texts->setSpacing(ui::GAP_LABEL);
	threadEyebrow = ui::eyebrow(QString());
	texts->addWidget(threadEyebrow);
	threadSubject = ui::title(QString());
	threadSubject->setWordWrap(true);
	threadSubject->setTextInteractionFlags(Qt::TextSelectableByMouse);
	texts->addWidget(threadSubject);
	threadMeta = ui::muted();
	texts->addWidget(threadMeta);
	head->addLayout(texts, 1);
	auto *side = new QVBoxLayout;
	side->setSpacing(6);
	threadStatus = chip();
	side->addWidget(threadStatus, 0, Qt::AlignRight);
	closeButton = new QPushButton(tr("Close request"));
	closeButton->setProperty("role", "secondary");
	connect(closeButton, &QPushButton::clicked, this, &SupportPanel::closeTicket);
	side->addWidget(closeButton, 0, Qt::AlignRight);
	side->addStretch(1);
	head->addLayout(side);
	v->addLayout(head);

	threadError = ui::muted();
	threadError->setWordWrap(true);
	threadError->setProperty("level", "error");
	threadError->hide();

	messages = new QVBoxLayout;
	messages->setSpacing(8);
	v->addLayout(messages);

	auto *reply = new QVBoxLayout;
	reply->setSpacing(6);
	threadSaid = ui::muted();
	threadSaid->hide();
	reply->addWidget(threadSaid);
	threadState = ui::muted();
	threadState->setWordWrap(true);
	threadState->hide();
	reply->addWidget(threadState);
	replyEdit = new QPlainTextEdit;
	replyEdit->setAccessibleName(tr("Reply"));
	replyEdit->setFixedHeight(84);
	send_on_ctrl_enter(replyEdit, [this]() { sendReply(); });
	reply->addWidget(replyEdit);
	reply->addWidget(threadError);
	auto *acts = new QHBoxLayout;
#ifdef __APPLE__
	auto *hint = ui::muted(tr("⌘ Enter sends. The team also gets it by email."));
#else
	auto *hint = ui::muted(tr("Ctrl+Enter sends. The team also gets it by email."));
#endif
	hint->setWordWrap(true);
	acts->addWidget(hint, 1);
	replyButton = new QPushButton(tr("Send reply"));
	replyButton->setProperty("role", "primary");
	connect(replyButton, &QPushButton::clicked, this, &SupportPanel::sendReply);
	acts->addWidget(replyButton, 0, Qt::AlignTop);
	reply->addLayout(acts);
	v->addLayout(reply);
	connect(replyEdit, &QPlainTextEdit::textChanged, this, [this]() {
		const QString r = replyEdit->toPlainText().trimmed();
		replyButton->setEnabled(busy.isEmpty() && !r.isEmpty() && r.size() <= MESSAGE_MAX);
	});
	v->addStretch(1);
	return content;
}

void SupportPanel::openThread(const QString &id)
{
	if (threadId != id) {
		thread = QJsonObject();
		replyEdit->clear();
		threadSaid->hide();
		threadError->hide();
	}
	threadId = id;
	showThread();
	setPane(Thread);
	loadThread();
}

void SupportPanel::loadThread()
{
	const QString id = threadId;
	api->get("/v1/support/tickets/" + QUrl::toPercentEncoding(id),
		 [this, id](int status, const QJsonDocument &doc, const QString &error) {
			 if (id != threadId)
				 return;
			 if (!error.isEmpty()) {
				 threadError->setText(error_text(status, error));
				 threadError->show();
				 return;
			 }
			 thread = doc.object();
			 showThread();
			 // Read now: the count looks again.
			 loadList();
		 });
}

void SupportPanel::showThread()
{
	while (QLayoutItem *item = messages->takeAt(0)) {
		delete item->widget();
		delete item;
	}
	const QJsonObject t = thread.value("ticket").toObject();
	const bool loaded = !t.isEmpty();
	const QString status = t.value("status").toString();
	const bool closed = status == "closed";
	threadEyebrow->setText(loaded ? tr("REQUEST #%1").arg(t.value("number").toInteger()) : tr("REQUEST"));
	threadSubject->setText(loaded ? t.value("subject").toString() : tr("Loading…"));
	const int count = t.value("messageCount").toInt();
	const QString opened = when_at(t.value("createdAt").toString());
	threadMeta->setText(!loaded       ? QString()
			    : counted("Opened %1 · 1 message", "Opened %1 · %n messages", count).arg(opened));
	threadStatus->setVisible(loaded);
	set_status(threadStatus, status);
	closeButton->setVisible(loaded && !closed);
	closeButton->setEnabled(busy.isEmpty());
	closeButton->setText(busy == "close" ? tr("Closing…") : tr("Close request"));

	for (const QJsonValue mv : thread.value("messages").toArray()) {
		const QJsonObject m = mv.toObject();
		const bool staff = m.value("author").toString() == "support";
		auto *box = new QFrame;
		box->setProperty("role", "message");
		box->setProperty("staff", staff);
		auto *bv = new QVBoxLayout(box);
		bv->setContentsMargins(10, 8, 10, 10);
		bv->setSpacing(4);
		auto *who = new QHBoxLayout;
		QString name = tr("You");
		if (staff) {
			const QString author = m.value("authorName").toString();
			name = author.isEmpty() || author == "VocalStack support" ? QStringLiteral("VocalStack")
										   : QStringLiteral("VocalStack · ") + author;
		}
		auto *whoLabel = new QLabel(name);
		QFont wf = whoLabel->font();
		wf.setWeight(QFont::DemiBold);
		whoLabel->setFont(wf);
		who->addWidget(whoLabel, 1);
		who->addWidget(ui::muted(when_at(m.value("createdAt").toString())));
		bv->addLayout(who);
		auto *text = new QLabel(m.value("text").toString());
		text->setTextFormat(Qt::PlainText);
		text->setWordWrap(true);
		text->setTextInteractionFlags(Qt::TextSelectableByMouse);
		bv->addWidget(text);
		messages->addWidget(box);
	}

	QString state;
	if (closed)
		state = tr("This request is closed. Reply to reopen it.");
	else if (status == "waiting")
		state = tr("The team has replied and is waiting for you.");
	threadState->setText(state);
	threadState->setVisible(!state.isEmpty());
	replyEdit->setPlaceholderText(closed ? tr("Write a reply to reopen the request") : tr("Write a reply"));
	replyEdit->setEnabled(loaded);
	replyButton->setText(busy == "reply" ? tr("Sending…") : closed ? tr("Reply and reopen") : tr("Send reply"));
	const QString r = replyEdit->toPlainText().trimmed();
	replyButton->setEnabled(loaded && busy.isEmpty() && !r.isEmpty() && r.size() <= MESSAGE_MAX);
}

void SupportPanel::sendReply()
{
	const QString r = replyEdit->toPlainText().trimmed();
	if (r.isEmpty() || !busy.isEmpty() || r.size() > MESSAGE_MAX || thread.isEmpty())
		return;
	const bool wasClosed = thread.value("ticket").toObject().value("status").toString() == "closed";
	busy = "reply";
	threadError->hide();
	threadSaid->hide();
	showThread();
	const QString id = threadId;
	api->post("/v1/support/tickets/" + QUrl::toPercentEncoding(id) + "/messages", {{"message", r}},
		  [this, id, wasClosed](int status, const QJsonDocument &, const QString &error) {
			  busy.clear();
			  if (id != threadId)
				  return;
			  if (!error.isEmpty()) {
				  threadError->setText(error_text(status, error));
				  threadError->show();
				  showThread();
				  return;
			  }
			  replyEdit->clear();
			  if (wasClosed) {
				  threadSaid->setText(tr("Request reopened."));
				  threadSaid->show();
			  }
			  showThread();
			  loadThread();
		  });
}

void SupportPanel::closeTicket()
{
	if (!busy.isEmpty() || threadId.isEmpty())
		return;
	busy = "close";
	threadError->hide();
	threadSaid->hide();
	showThread();
	const QString id = threadId;
	api->post("/v1/support/tickets/" + QUrl::toPercentEncoding(id) + "/close", {},
		  [this, id](int status, const QJsonDocument &, const QString &error) {
			  busy.clear();
			  if (id != threadId)
				  return;
			  if (!error.isEmpty()) {
				  threadError->setText(error_text(status, error));
				  threadError->show();
				  showThread();
				  return;
			  }
			  threadSaid->setText(tr("Request closed."));
			  threadSaid->show();
			  showThread();
			  loadThread();
		  });
}
