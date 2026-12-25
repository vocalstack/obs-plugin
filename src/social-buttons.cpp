#include "social-buttons.hpp"

#include "api.hpp"
#include "connect-url.hpp"
#include "mirror.hpp"
#include "ui.hpp"

#include <QBuffer>
#include <QEvent>
#include <QFile>
#include <QHBoxLayout>
#include <QIcon>
#include <QImageReader>
#include <QLabel>
#include <QPointer>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

static constexpr int MARK = 20;
static constexpr int MARK_TILE = 44, NAME_GAP = 10, NAME_PAD = 12, NAMED_UP_TO = 2;

// The mark from ui.qrc, `currentColor` as `ink`, sharp at 1x to 3x; null
// when the SVG reader is missing.
static QIcon mark(const QString &id, const QColor &ink)
{
	QFile f(QStringLiteral(":/vocalstack/social-%1.svg").arg(id));
	if (!f.open(QIODevice::ReadOnly))
		return {};
	const QByteArray svg = f.readAll().replace("currentColor", ink.name().toLatin1());
	QIcon icon;
	for (int scale = 1; scale <= 3; scale++) {
		QBuffer buffer;
		buffer.setData(svg);
		QImageReader reader(&buffer, "svg");
		reader.setScaledSize(QSize(MARK * scale, MARK * scale));
		const QImage image = reader.read();
		if (image.isNull())
			return {};
		icon.addPixmap(QPixmap::fromImage(image));
	}
	return icon;
}

class SocialTile : public QToolButton {
public:
	using QToolButton::QToolButton;

protected:
	void paintEvent(QPaintEvent *event) override
	{
		if (toolButtonStyle() != Qt::ToolButtonTextBesideIcon) {
			QToolButton::paintEvent(event);
			return;
		}
		QStylePainter p(this);
		QStyleOptionToolButton opt;
		initStyleOption(&opt);
		opt.text.clear();
		opt.icon = QIcon();
		p.drawComplexControl(QStyle::CC_ToolButton, opt);
		const int nameWidth = fontMetrics().horizontalAdvance(text());
		const bool named = MARK + NAME_GAP + nameWidth + 2 * NAME_PAD <= width();
		const int x = (width() - MARK - (named ? NAME_GAP + nameWidth : 0)) / 2;
		// The mark before the name, the way the interface reads; a logo is
		// never mirrored.
		ui::Mirror mirror(p, this);
		mirror.upright(QRect(x, (height() - MARK) / 2, MARK, MARK), [&](const QRectF &at) {
			icon().paint(&p, at.toRect(), Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
		});
		if (!named)
			return;
		p.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText));
		mirror.text(QRect(x + MARK + NAME_GAP, 0, nameWidth + 1, height()), Qt::AlignLeft | Qt::AlignVCenter,
			    text());
	}
};

SocialButtons::SocialButtons(Api *api, QWidget *parent) : QWidget(parent), api(api)
{
	auto *v = new QVBoxLayout(this);
	v->setContentsMargins(0, 0, 0, ui::GAP_SECTION);
	v->setSpacing(12);
	auto *divider = new QHBoxLayout;
	divider->setSpacing(8);
	divider->addWidget(ui::rule(), 1, Qt::AlignVCenter);
	divider->addWidget(ui::muted(tr("or continue with")));
	divider->addWidget(ui::rule(), 1, Qt::AlignVCenter);
	v->addLayout(divider);

	auto *row = new QHBoxLayout;
	row->setSpacing(10);
	for (const SocialProvider &p : SOCIAL_PROVIDERS) {
		const QString id = QString::fromLatin1(p.id);
		auto *b = new SocialTile;
		b->setProperty("role", "social");
		b->setProperty("provider", id);
		b->setAccessibleName(tr("Continue with %1").arg(QString::fromLatin1(p.name)));
		b->setToolButtonStyle(Qt::ToolButtonIconOnly);
		b->setIconSize(QSize(MARK, MARK));
		b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		b->setMinimumWidth(MARK_TILE);
		b->setCursor(Qt::PointingHandCursor);
		b->hide();
		connect(b, &QToolButton::clicked, this, [this, id]() {
			if (!waiting)
				emit chosen(id);
		});
		row->addWidget(b, 1);
		tiles << b;
	}
	v->addLayout(row);
	hide();
	if (parent)
		parent->installEventFilter(this);
}

void SocialButtons::setWanted(bool on)
{
	wanted = on;
	setVisible(wanted && offered && !offered->isEmpty());
	ask();
}

void SocialButtons::ask()
{
	if (offered || asking || !wanted || !api)
		return;
	asking = true;
	QPointer<SocialButtons> self(this);
	api->appCall("GET", "/app/features", QString(), QJsonObject(),
		     [self](int status, const QJsonDocument &body, const QString &error) {
			     if (!self)
				     return;
			     self->asking = false;
			     self->offered = social_providers_offered(status, body, error);
			     if (self->offered)
				     self->setTiles(*self->offered);
		     });
}

void SocialButtons::setTiles(const QStringList &ids)
{
	for (QToolButton *b : tiles)
		b->setVisible(ids.contains(b->property("provider").toString()));
	drawMarks();
	setVisible(wanted && !ids.isEmpty());
}

void SocialButtons::drawMarks()
{
	ink = palette().color(QPalette::ButtonText);
	const auto shown = std::count_if(tiles.cbegin(), tiles.cend(), [](QToolButton *b) { return !b->isHidden(); });
	for (QToolButton *b : tiles) {
		const QString id = b->property("provider").toString();
		const QIcon icon = mark(id, ink);
		const bool named = icon.isNull() || shown <= NAMED_UP_TO;
		b->setIcon(icon);
		b->setText(named ? social_provider_name(id) : QString());
		b->setToolButtonStyle(icon.isNull() ? Qt::ToolButtonTextOnly
				      : named       ? Qt::ToolButtonTextBesideIcon
						    : Qt::ToolButtonIconOnly);
	}
}

void SocialButtons::setWaiting(bool on, const QString &id)
{
	waiting = on;
	for (QToolButton *b : tiles) {
		const bool opening = on && b->property("provider").toString() == id;
		b->setEnabled(!on || opening);
		b->setProperty("busy", opening);
		ui::repolish(b);
	}
}

void SocialButtons::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::PaletteChange && palette().color(QPalette::ButtonText) != ink)
		drawMarks();
}

bool SocialButtons::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == parent() && event->type() == QEvent::Show)
		ask();
	return QWidget::eventFilter(watched, event);
}
