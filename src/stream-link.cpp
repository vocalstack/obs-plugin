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

// The least of an address worth saying beside its buttons.
static constexpr int ADDRESS_ROOM = 96;

LinkLine::LinkLine(QWidget *parent) : QWidget(parent)
{
	row = new QBoxLayout(QBoxLayout::LeftToRight, this);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(4);
	label = new ElidedLabel;
	label->setElideMode(Qt::ElideMiddle);
	label->setProperty("role", "muted");
	// On the buttons' baseline: their text sits 1 px low in its pill.
	label->setContentsMargins(0, 1, 0, 0);
	row->addWidget(label, 1, Qt::AlignVCenter);
	// The two together, at the right end of their line whichever it is.
	auto *h = new QHBoxLayout;
	h->setContentsMargins(0, 0, 0, 0);
	h->setSpacing(4);
	h->addStretch(1);
	row->addLayout(h);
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
	open->setAccessibleName(tr("Open ↗"));
	open->setMinimumWidth(1); // its arrow alone, in a line too short for its word
	connect(open, &QToolButton::clicked, this, [this]() {
		if (!address.isEmpty())
			QDesktopServices::openUrl(QUrl(address));
	});
	h->addWidget(open);
}

// By Copy's own word, whatever it says for a moment (✓ Copied): the line
// stays as it is while it says it.
int LinkLine::foldsBelow() const
{
	return ADDRESS_ROOM + row->spacing() + buttonsWidth(tr("Open ↗"));
}

// Copy and Open side by side, Open saying `words`. By Copy's own word,
// whatever it says for a moment.
int LinkLine::buttonsWidth(const QString &words) const
{
	const int copyWide = chromeWidth(copy) + wordsWidth(copy, tr("Copy"));
	return copyWide + row->spacing() + chromeWidth(open) + wordsWidth(open, words);
}

// Open's arrow alone at the least: two words of a language whose words are
// long (Копировать, Открыть) are wider than the narrowest dock.
QSize LinkLine::minimumSizeHint() const
{
	return QSize(buttonsWidth(QStringLiteral("↗")), QWidget::minimumSizeHint().height());
}

void LinkLine::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	const QBoxLayout::Direction way = width() < foldsBelow() ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
	if (row->direction() != way)
		row->setDirection(way);
	const QString words = width() < buttonsWidth(tr("Open ↗")) ? QStringLiteral("↗") : tr("Open ↗");
	if (open->text() != words)
		open->setText(words);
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

// An error as the API or the network words it, for a line that wraps: a
// word too long for a narrow dock's line (an address, a code) may break
// anywhere, by a zero-width space after every few of its letters. Words of
// an ordinary length are left whole.
static QString breakable(const QString &text)
{
	static constexpr int LONG_WORD = 16, PIECE = 8;
	QString out;
	int from = 0;
	while (from < text.size()) {
		int to = from;
		while (to < text.size() && !text.at(to).isSpace())
			to++;
		const QString word = text.mid(from, to - from);
		// Latin letters, figures and signs only: a sentence of a language
		// written without spaces (Thai, Japanese, Chinese) is no long word,
		// and breaks where its own writing lets it.
		bool latin = true;
		for (const QChar c : word)
			latin = latin && c.unicode() < 0x0250;
		if (word.size() <= LONG_WORD || !latin) {
			out += word;
		} else {
			for (int i = 0; i < word.size(); i++) {
				out += word.at(i);
				if ((i + 1) % PIECE == 0 && i + 1 < word.size() && !word.at(i).isHighSurrogate())
					out += QChar(0x200B);
			}
		}
		while (to < text.size() && text.at(to).isSpace())
			out += text.at(to++);
		from = to;
	}
	return out;
}

StreamLinkOffer::StreamLinkOffer(QWidget *parent) : QWidget(parent)
{
	auto *v = new QVBoxLayout(this);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(0);
	link = new LinkLine;
	link->hide();
	v->addWidget(link);
	// This stream's link could not be made: in the warning colour, wrapped
	// as the dock is wide, Try again at its end.
	failure = muted();
	failure->setTextFormat(Qt::RichText);
	failure->setProperty("level", "warn");
	failure->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
	// Whatever the error says, it wraps rather than widen the page.
	failure->setMinimumWidth(1);
	connect(failure, &QLabel::linkActivated, this, &StreamLinkOffer::retry);
	failure->hide();
	v->addWidget(failure);
	const int lineHeight = link->sizeHint().height();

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
	qrButton->setMinimumWidth(1); // showQr says it in fewer words, rather than widen the page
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
		// Beside the count, or the little its empty place still takes.
		int room = width() - wordsWidth(qrButton, text) - chromeWidth(qrButton) - second->layout()->spacing() -
			   qMax(viewers->minimumSizeHint().width(),
				viewers->fullText().isEmpty() ? 0 : viewers->sizeHint().width());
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
	QString text;
	if (s.phase == Phase::Failed)
		text = tr("Couldn't make the viewer link: %1").arg(breakable(s.error).toHtmlEscaped()) +
		       QStringLiteral(" <a href=\"retry\" style=\"color:%1; text-decoration:none;\">%2</a>")
			       .arg(Theme::of(this).brand, tr("Try again"));
	if (failure->text() != text)
		failure->setText(text);
	failure->setVisible(!text.isEmpty());

	// A count needs no plural this way.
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
