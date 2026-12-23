#include "viewers-line.hpp"

#include "ui.hpp"

#include <QLabel>
#include <QResizeEvent>
#include <QToolButton>
#include <QVBoxLayout>

ViewersLine::ViewersLine(QWidget *parent) : QWidget(parent)
{
	auto *v = new QVBoxLayout(this);
	// Transcript ↗ is a little taller than a line of text.
	v->setContentsMargins(0, 2, 0, 2);
	v->setSpacing(0);
	text = ui::muted(QString(), this);
	text->setTextFormat(Qt::RichText);
	// One line of words sits at the top of the two the line always has.
	text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	connect(text, &QLabel::linkActivated, this, &ViewersLine::routeClicked);
	v->addWidget(text);
	probe = ui::muted(QString(), this);
	probe->setTextFormat(Qt::RichText);
	probe->hide();
	transcript = ui::linkButton(tr("Transcript ↗"), this, "muted");
	transcript->setToolTip(tr("Show the live transcript in a window you can move to another monitor"));
	connect(transcript, &QToolButton::clicked, this, &ViewersLine::transcriptClicked);
	transcript->hide();
	fit(); // its height, before it says anything
}

void ViewersLine::setLine(const ViewersGet &l, bool withTranscript)
{
	line = l;
	transcriptShown = withTranscript;
	const char *level = line.warn ? "warn" : "";
	if (text->property("level").toString() != QLatin1String(level)) {
		text->setProperty("level", level);
		ui::repolish(text);
	}
	transcript->setVisible(transcriptShown);
	fit();
}

void ViewersLine::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	if (event->size().width() != event->oldSize().width())
		fit();
	place();
}

void ViewersLine::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	fit(); // in the font it has now
}

// A form as rich text: a route and the dot after it stay on one line, and
// so do a link's words.
QString ViewersLine::html(const ViewersGetForm &form) const
{
	const QString dot = QStringLiteral("&nbsp;· ");
	QString h = form.text.toHtmlEscaped().replace(QStringLiteral(" · "), dot);
	QStringList links;
	for (const auto &[which, words] : form.links)
		links << QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:none;\">%3</a>")
				 .arg(which, ui::Theme::of(this).brand,
				      words.toHtmlEscaped().replace(QLatin1Char(' '), QStringLiteral("&nbsp;")));
	if (!links.isEmpty())
		h += QLatin1Char(' ') + links.join(dot);
	return h;
}

void ViewersLine::fit()
{
	const QMargins m = layout()->contentsMargins();
	const int width = this->width() - m.left() - m.right();
	// Two lines high in every state and at every width: a line that grew
	// and shrank with its words moved the row over it.
	probe->setFont(text->font());
	probe->setText(QStringLiteral("n"));
	const int oneLine = probe->heightForWidth(1000);
	const int high = 2 * oneLine + m.top() + m.bottom();
	if (minimumHeight() != high || maximumHeight() != high)
		setFixedHeight(high);
	linesBottom = m.top() + 2 * oneLine;
	if (line.forms.isEmpty() || width <= 0)
		return;
	// Transcript ↗ has the end of the second line. Words that take one
	// line are clear of it. Words that take two leave it room: one word
	// nobody sees after them, which must end the second line with them,
	// of narrow letters so it is as wide as the link and less than a
	// letter wider (the link's own padding keeps it clear of the words).
	QString room;
	if (transcriptShown) {
		transcript->adjustSize();
		const QFontMetrics fm = text->fontMetrics();
		QString word(QLatin1Char('i'));
		while (fm.horizontalAdvance(word) < transcript->width() && word.size() < 200)
			word += QLatin1Char('i');
		room = QStringLiteral(" <span style=\"color:transparent;\">%1</span>").arg(word);
	}
	QString shown;
	int at = 0;
	for (; at < line.forms.size(); at++) {
		const bool shortest = at == line.forms.size() - 1;
		shown = html(line.forms[at]);
		probe->setText(shown);
		const int alone = probe->heightForWidth(width);
		if (!transcriptShown) {
			if (shortest || alone <= 2 * oneLine)
				break;
			continue;
		}
		if (alone <= oneLine)
			break;
		shown += room;
		probe->setText(shown);
		if (shortest || probe->heightForWidth(width) <= 2 * oneLine)
			break;
	}
	if (text->text() != shown)
		text->setText(shown);
	const ViewersGetForm &form = line.forms[at], &full = line.forms.first();
	// Links: reachable from the keyboard; plain words take no focus.
	const Qt::TextInteractionFlags byLinks = Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard;
	text->setTextInteractionFlags(form.links.isEmpty() ? Qt::TextInteractionFlags(Qt::NoTextInteraction) : byLinks);
	auto said = [](const ViewersGetForm &f) {
		QStringList links;
		for (const auto &pair : f.links)
			links << pair.second;
		return links.isEmpty() ? f.text : f.text + QLatin1Char(' ') + links.join(QStringLiteral(" · "));
	};
	// A shorter form says the full one on hover.
	text->setToolTip(at > 0 ? said(full) : QString());
	text->setAccessibleName(said(full));
	place();
}

// Transcript ↗ at the right end of the second line, level with its words:
// the same place whatever the line says.
void ViewersLine::place()
{
	if (!transcriptShown)
		return;
	const int lineHeight = text->fontMetrics().lineSpacing();
	transcript->move(width() - transcript->width(), linesBottom - (lineHeight + transcript->height()) / 2);
	transcript->raise();
}
