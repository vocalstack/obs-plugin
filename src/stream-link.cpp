#include "stream-link.hpp"

#include "ui.hpp"

#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QToolButton>
#include <QUrl>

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
	copy->setToolTip(tr("Copy the link"));
	connect(copy, &QToolButton::clicked, this, [this]() {
		if (address.isEmpty())
			return;
		QGuiApplication::clipboard()->setText(address);
		flash(copy, tr("✓ Copied"));
	});
	h->addWidget(copy);
	open = linkButton(tr("Open ↗"), nullptr, "muted");
	open->setToolTip(tr("Open the link in your browser"));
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

QString StreamLinkOffer::linkName(StreamLink kind)
{
	switch (kind) {
	case StreamLink::Broadcast:
		return tr("Broadcast link");
	case StreamLink::Video:
		return tr("Player link");
	case StreamLink::Transcript:
		break;
	}
	return tr("Captions link");
}

StreamLinkOffer::StreamLinkOffer(QWidget *parent) : QWidget(parent)
{
	auto *h = new QHBoxLayout(this);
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
	undoButton->setToolTip(tr("Don't make a link when you start"));
	connect(undoButton, &QToolButton::clicked, this, &StreamLinkOffer::undo);
	h->addWidget(undoButton);
	retryButton = linkButton(tr("Try again"));
	connect(retryButton, &QToolButton::clicked, this, &StreamLinkOffer::retry);
	h->addWidget(retryButton);
	chooseButton = linkButton(tr("Choose"));
	chooseButton->setToolTip(tr("Choose how viewers get these languages"));
	connect(chooseButton, &QToolButton::clicked, this, &StreamLinkOffer::choose);
	h->addWidget(chooseButton);
	// One line, whichever it says: the height of its buttons.
	setFixedHeight(qMax(undoButton->sizeHint().height(), link->sizeHint().height()));
}

void StreamLinkOffer::setState(const State &s)
{
	const bool ready = s.phase == Phase::Ready && !s.url.isEmpty();
	link->setUrl(ready ? s.url : QString());
	link->setVisible(ready);
	status->setVisible(!ready);
	undoButton->setVisible(s.phase == Phase::Armed);
	retryButton->setVisible(s.phase == Phase::Failed);
	chooseButton->setVisible(s.phase == Phase::Unchosen);
	const char *level = "";
	QString text;
	switch (s.phase) {
	case Phase::Unchosen:
		text = tr("%1: no link").arg(s.languages.join(QStringLiteral(", ")));
		break;
	case Phase::Armed:
		text = tr("✓ %1 · made when you start").arg(linkName(s.kind));
		break;
	case Phase::Making:
		text = tr("Making the link…");
		break;
	case Phase::Failed:
		text = tr("Couldn't make the link: %1").arg(s.error);
		level = "warn";
		break;
	case Phase::Ready:
		break;
	}
	status->setFullText(text);
	status->setToolTip(s.phase == Phase::Failed || s.phase == Phase::Unchosen ? text : QString());
	if (status->property("level").toString() != QLatin1String(level)) {
		status->setProperty("level", level);
		repolish(status);
	}
}

} // namespace ui
