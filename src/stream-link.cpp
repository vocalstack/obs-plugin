#include "stream-link.hpp"

#include "ui.hpp"

#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace ui {

LinkLine::LinkLine(QWidget *parent) : QWidget(parent)
{
	auto *h = new QHBoxLayout(this);
	h->setContentsMargins(0, 0, 0, 0);
	h->setSpacing(4);
	label = new ElidedLabel;
	label->setElideMode(Qt::ElideMiddle);
	label->setProperty("role", "muted");
	// On the buttons' baseline: their text sits 1 px low in its pill.
	label->setContentsMargins(0, 1, 0, 0);
	h->addWidget(label, 1, Qt::AlignVCenter);
	copy = linkButton(tr("Copy"));
	copy->setToolTip(tr("Copy the viewer link"));
	connect(copy, &QToolButton::clicked, this, [this]() {
		if (address.isEmpty())
			return;
		QGuiApplication::clipboard()->setText(address);
		flash(copy, tr("✓ Copied"));
	});
	h->addWidget(copy);
	open = linkButton(tr("Open ↗"), nullptr, "muted");
	open->setToolTip(tr("Open the viewer link in your browser"));
	connect(open, &QToolButton::clicked, this, [this]() {
		if (!address.isEmpty())
			QDesktopServices::openUrl(QUrl(address));
	});
	h->addWidget(open);
}

void LinkLine::setUrl(const QString &url)
{
	address = url;
	// Without https:// it reads as an address and fits better.
	QString shown = url;
	if (shown.startsWith(QLatin1String("https://")))
		shown.remove(0, 8);
	label->setFullText(shown);
	label->setToolTip(url);
}

QString StreamLinkOffer::kindHint(StreamLink kind)
{
	switch (kind) {
	case StreamLink::Broadcast:
		return tr("Opens your broadcast's page, the same link every stream");
	case StreamLink::Video:
		return tr("Opens your video with captions");
	case StreamLink::Transcript:
		break;
	}
	return tr("Opens the captions page");
}

StreamLinkOffer::StreamLinkOffer(QWidget *parent) : QWidget(parent)
{
	auto *v = new QVBoxLayout(this);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(0);
	auto *first = new QWidget;
	v->addWidget(first);
	auto *h = new QHBoxLayout(first);
	h->setContentsMargins(0, 0, 0, 0);
	h->setSpacing(4);
	status = new ElidedLabel;
	status->setProperty("role", "muted");
	status->setElideMode(Qt::ElideRight);
	// On the buttons' baseline, as LinkLine's address is.
	status->setContentsMargins(0, 1, 0, 0);
	h->addWidget(status, 1, Qt::AlignVCenter);
	link = new LinkLine;
	h->addWidget(link, 1);
	undoButton = linkButton(tr("Undo"), nullptr, "muted");
	undoButton->setToolTip(tr("Don't make a viewer link when you start"));
	connect(undoButton, &QToolButton::clicked, this, &StreamLinkOffer::undo);
	h->addWidget(undoButton);
	retryButton = linkButton(tr("Try again"));
	connect(retryButton, &QToolButton::clicked, this, &StreamLinkOffer::retry);
	h->addWidget(retryButton);
	createButton = linkButton(tr("Create"));
	createButton->setToolTip(tr("Create this stream's viewer link"));
	connect(createButton, &QToolButton::clicked, this, &StreamLinkOffer::create);
	h->addWidget(createButton);
	// One line, whichever it says: the height of its buttons.
	const int lineHeight = qMax(undoButton->sizeHint().height(), link->sizeHint().height());
	first->setFixedHeight(lineHeight);

	// Under a link that is there: who has it open, and its QR code.
	second = new QWidget;
	auto *sh = new QHBoxLayout(second);
	sh->setContentsMargins(0, 0, 0, 0);
	sh->setSpacing(4);
	viewers = new ElidedLabel;
	viewers->setProperty("role", "muted");
	viewers->setElideMode(Qt::ElideRight);
	viewers->setTextInteractionFlags(Qt::NoTextInteraction);
	viewers->setContentsMargins(0, 1, 0, 0);
	sh->addWidget(viewers, 1, Qt::AlignVCenter);
	qrButton = linkButton(tr("Add QR code to scene"));
	connect(qrButton, &QToolButton::clicked, this, &StreamLinkOffer::addQr);
	sh->addWidget(qrButton);
	second->setFixedHeight(lineHeight);
	second->hide();
	v->addWidget(second);
}

void StreamLinkOffer::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	showQr();
}

// The QR code's words. To add it: in full where the line has room for them
// beside the count, else "Add QR code", so the line never asks the page to
// be wider. In Studio mode it goes on the Program scene, which both forms
// say; on hover, whether that is on air.
void StreamLinkOffer::showQr()
{
	if (qr == Qr::None)
		return;
	QString text = tr("✓ QR in scene");
	if (qr == Qr::Add && noScene) {
		text = tr("No scene to add it to");
	} else if (qr == Qr::Add) {
		text = toProgram ? tr("Add QR code to Program") : tr("Add QR code to scene");
		const QFontMetrics fm(qrButton->font());
		const int chrome = qrButton->sizeHint().width() - fm.horizontalAdvance(qrButton->text());
		int room = width() - fm.horizontalAdvance(text) - chrome;
		if (!viewers->fullText().isEmpty())
			room -= viewers->sizeHint().width() + second->layout()->spacing();
		if (room < 0)
			text = toProgram ? tr("QR to Program") : tr("Add QR code");
	}
	if (qrButton->text() != text)
		qrButton->setText(text);
	qrButton->setToolTip(qr == Qr::InScene ? tr("The VocalStack Broadcast Link source is in this scene: viewers "
						    "scan its QR code to open the viewer link")
			     : !toProgram     ? tr("Add the VocalStack Broadcast Link source to this scene: a QR code "
						    "viewers scan to open the viewer link")
			     : onAir	      ? tr("Goes on air right away")
					      : tr("Adds to the Program scene"));
}

void StreamLinkOffer::setProgram(bool studio, bool air)
{
	if (studio == toProgram && air == onAir)
		return;
	toProgram = studio;
	onAir = air;
	showQr();
}

void StreamLinkOffer::sayNoScene()
{
	noScene = true;
	showQr();
	QTimer::singleShot(2500, this, [this]() {
		noScene = false;
		showQr();
	});
}

void StreamLinkOffer::setState(const State &s)
{
	const bool ready = s.phase == Phase::Ready && !s.url.isEmpty();
	link->setUrl(ready ? s.url : QString());
	link->setVisible(ready);
	status->setVisible(!ready);
	undoButton->setVisible(s.phase == Phase::Armed);
	retryButton->setVisible(s.phase == Phase::Failed);
	createButton->setVisible(s.phase == Phase::Unchosen);
	const char *level = "";
	QString text, tip;
	switch (s.phase) {
	case Phase::Unchosen:
		text = tr("No viewer link yet");
		break;
	case Phase::Armed:
		// One name for every kind; which kind it will be, on hover.
		text = tr("Viewer link · made when you start");
		tip = kindHint(s.kind);
		break;
	case Phase::Making:
		text = tr("Making the viewer link…");
		tip = kindHint(s.kind);
		break;
	case Phase::Failed:
		text = tr("Couldn't make the viewer link: %1").arg(s.error);
		tip = text;
		level = "warn";
		break;
	case Phase::Ready:
		break;
	}
	status->setFullText(text);
	status->setToolTip(tip);
	if (status->property("level").toString() != QLatin1String(level)) {
		status->setProperty("level", level);
		repolish(status);
	}

	// A count needs no plural this way: no translator is loaded to pick one.
	const bool counted = ready && s.viewers >= 0;
	viewers->setFullText(counted ? tr("%1 on the link now").arg(s.viewers) : QString());
	viewers->setToolTip(counted ? tr("How many people have the viewer link open now") : QString());
	qr = ready ? s.qr : Qr::None;
	qrButton->setVisible(qr != Qr::None);
	qrButton->setEnabled(qr == Qr::Add);
	second->setVisible(counted || qr != Qr::None);
	showQr();
}

} // namespace ui
