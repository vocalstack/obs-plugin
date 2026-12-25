#include "metadata-panel.hpp"

#include "api.hpp"
#include "mirror.hpp"
#include "settings.hpp"
#include "ui.hpp"

#include <QApplication>
#include <QComboBox>
#include <QCompleter>
#include <QDateTime>
#include <QDoubleValidator>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QSvgRenderer>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

// The fields and recent values are read again after this long, when the
// list of fields opens.
static constexpr qint64 FRESH_MS = 5 * 60 * 1000;
// How many recent transcriptions the values offered come from.
static constexpr int RECENT = 50;

static const struct {
	const char *type;
	const char *label;
} TYPES[] = {
	{"text", QT_TRANSLATE_NOOP("MetadataPanel", "Text")},
	{"long_text", QT_TRANSLATE_NOOP("MetadataPanel", "Long text")},
	{"number", QT_TRANSLATE_NOOP("MetadataPanel", "Number")},
	{"boolean", QT_TRANSLATE_NOOP("MetadataPanel", "Yes or no")},
	{"date", QT_TRANSLATE_NOOP("MetadataPanel", "Date")},
	{"link", QT_TRANSLATE_NOOP("MetadataPanel", "Link")},
	{"choice", QT_TRANSLATE_NOOP("MetadataPanel", "Choice")},
	{"multi_choice", QT_TRANSLATE_NOOP("MetadataPanel", "Several choices")},
};

// An icon VocalStack gives as SVG (drawn in currentColor), in this colour,
// px square; none for what does not read.
// Values typed one after another with commas between: the comma of any
// keyboard (Arabic's, Chinese's and Japanese's are other signs).
static QStringList comma_parts(const QString &typed)
{
	static const QRegularExpression comma(QStringLiteral("[,،，、]"));
	return typed.split(comma, Qt::SkipEmptyParts);
}

static QPixmap tinted_icon(const QString &svg, const QColor &color, int px, qreal dpr)
{
	if (svg.isEmpty())
		return QPixmap();
	QString inked = svg;
	inked.replace(QStringLiteral("currentColor"), color.name());
	QSvgRenderer r(inked.toUtf8());
	if (!r.isValid())
		return QPixmap();
	QPixmap pm(QSize(px, px) * dpr);
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	r.render(&p, QRectF(0, 0, px, px));
	return pm;
}

// The fields folded to one line: each one's name, and its value when it
// has one, as many as fit and "+N" for the rest. A click opens the fields,
// at the one clicked.
class MetadataSummary : public QAbstractButton {
public:
	struct Item {
		QString key, name, value; // value empty: not filled in
	};

	explicit MetadataSummary(QWidget *parent = nullptr) : QAbstractButton(parent)
	{
		setCursor(Qt::PointingHandCursor);
		// Folded, the line is the button that opens the fields: Tab
		// reaches it, Space opens it.
		setFocusPolicy(Qt::TabFocus);
		setAttribute(Qt::WA_Hover);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	}

	void setItems(const QList<Item> &list)
	{
		items = list;
		QStringList lines;
		for (const Item &i : items)
			lines << (i.value.isEmpty() ? i.name : QStringLiteral("%1: %2").arg(i.name, i.value));
		setToolTip(lines.join('\n'));
		setAccessibleName(MetadataPanel::tr("Metadata: %1").arg(lines.join(QStringLiteral(", "))));
		update();
	}

	// The field under the pointer when the click began; empty: none.
	QString clickedKey;

	QSize sizeHint() const override { return QSize(160, HEIGHT); }
	QSize minimumSizeHint() const override { return QSize(60, HEIGHT); }

protected:
	void mousePressEvent(QMouseEvent *event) override
	{
		clickedKey.clear();
		for (const auto &hit : hits)
			if (hit.first.contains(ui::unmirrored(this, event->position()).toPoint()))
				clickedKey = hit.second;
		QAbstractButton::mousePressEvent(event);
	}

	void paintEvent(QPaintEvent *) override
	{
		const ui::Theme t = ui::Theme::of(this);
		const QStringList rgb = t.fgRgb.split(',');
		const QColor fg(rgb.value(0).toInt(), rgb.value(1).toInt(), rgb.value(2).toInt());
		const bool lit = underMouse() || isDown();
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);

		// A quiet card, as the script's rows are.
		QColor fill = fg, edge = fg;
		fill.setAlpha(isDown() ? 20 : lit ? 14 : 8);
		edge.setAlpha(lit ? 44 : 18);
		if (hasFocus())
			edge = QColor(t.brand);
		p.setPen(QPen(edge, 1));
		p.setBrush(fill);
		p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
		ui::Mirror mirror(p, this);

		// The chevron that opens it, inside on the right.
		const QColor muted(t.muted), ink = palette().text().color();
		{
			const qreal cx = width() - PAD - CHEVRON / 2.0, cy = height() / 2.0;
			p.setPen(QPen(lit ? ink : muted, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			p.setBrush(Qt::NoBrush);
			p.drawPolyline(QPolygonF{QPointF(cx - 5, cy - 2.5), QPointF(cx, cy + 2.5), QPointF(cx + 5, cy - 2.5)});
		}

		hits.clear();
		if (items.isEmpty())
			return;
		const int right = width() - PAD - CHEVRON - GAP / 2; // where the text ends
		const QFontMetrics fm = p.fontMetrics();
		// A pixel spare, so a name measured to fit is not elided.
		auto adv = [&fm](const QString &text) { return fm.horizontalAdvance(text) + 1; };
		const QString colon = QStringLiteral(": ");
		const int room = right - PAD;
		auto plus = [](int n) { return QStringLiteral("+%1").arg(n); };
		QFont bold = font();
		bold.setWeight(QFont::DemiBold);
		const QFontMetrics bm(bold);
		const auto more = [&](int n) { return bm.horizontalAdvance(plus(n)) + 1; };

		// The values too when every field fits with them (a long one
		// shortened); else the names alone, those filled in brighter.
		const int valueCap = qMax(60, room * 2 / 5);
		QList<int> widths;
		for (const Item &i : items)
			widths << (i.value.isEmpty() ? adv(i.name) : adv(i.name + colon) + qMin(adv(i.value), valueCap));
		const bool values = metadata::fitting(widths, GAP, more, room) == items.size();
		if (!values) {
			widths.clear();
			for (const Item &i : items)
				widths << adv(i.name);
		}
		const int shown = metadata::fitting(widths, GAP, more, room);
		const int left = int(items.size()) - shown;
		const int tail = left ? GAP + more(left) : 0;

		int x = PAD;
		const int h = height();
		auto draw = [&](const QString &text, const QColor &c, int w) {
			p.setPen(c);
			mirror.text(QRect(x, 0, w, h), Qt::AlignLeft | Qt::AlignVCenter, text);
			x += w;
		};
		for (int k = 0; k < shown; k++) {
			const Item &i = items.at(k);
			const int start = x;
			// Its own width, or, alone and too long, what is left beside "+N".
			const int mine = qMin(widths.at(k), right - x - (k + 1 == shown ? tail : 0));
			if (values && !i.value.isEmpty()) {
				const int nameW = adv(i.name + colon);
				draw(i.name + colon, muted, nameW);
				const int valueW = mine - nameW;
				draw(fm.elidedText(i.value, Qt::ElideRight, valueW), ink, valueW);
			} else {
				draw(fm.elidedText(i.name, Qt::ElideRight, mine), i.value.isEmpty() ? muted : ink, mine);
			}
			hits.append({QRect(start, 0, x - start, h), i.key});
			if (k + 1 < shown || left) {
				// A middle dot, centred in the gap.
				QColor dot = muted;
				dot.setAlpha(150);
				p.setPen(Qt::NoPen);
				p.setBrush(dot);
				p.drawEllipse(QPointF(x + GAP / 2.0, h / 2.0), 1.5, 1.5);
				x += GAP;
			}
		}
		if (left) {
			p.setFont(bold);
			p.setPen(lit ? ink : muted);
			mirror.text(QRect(x, 0, right - x, h), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextForceLeftToRight, plus(left));
		}
	}

private:
	static constexpr int PAD = 12, GAP = 15, HEIGHT = 34, CHEVRON = 10;
	QList<Item> items;
	QList<QPair<QRect, QString>> hits;
};

MetadataPanel::MetadataPanel(Api *api_, Settings *settings_, QWidget *parent)
	: QWidget(parent), api(api_), settings(settings_)
{
	auto *v = new QVBoxLayout(this);
	v->setContentsMargins(0, 0, 0, 0);
	v->setSpacing(ui::GAP_LABEL);

	// As tall folded as open (the chevron and + Add field come and go), so
	// the heading does not move.
	headRow = new QWidget;
	headRow->setFixedHeight(28);
	auto *head = new QHBoxLayout(headRow);
	head->setContentsMargins(0, 0, 0, 0);
	head->setSpacing(6);
	headName = ui::eyebrow(tr("Metadata"));
	head->addWidget(headName);
	// Folded, the fields are one line under the heading, its chevron
	// inside; open, this one beside the heading folds them again.
	// Remembered between runs.
	foldButton = new ui::Disclosure(QString());
	foldButton->setFixedSize(28, 28);
	foldButton->setAccessibleName(tr("Metadata fields"));
	foldButton->setChecked(settings->metadataOpen);
	connect(foldButton, &QAbstractButton::toggled, this, &MetadataPanel::setOpen);
	head->addWidget(foldButton);
	head->addStretch(1);
	// Adding a field is for the open fields (or the first one).
	addButton = ui::linkButton(tr("+ Add field"));
	addButton->setToolTip(tr("Add a detail saved with each stream on this broadcast"));
	addButton->setAccessibleName(tr("Add field"));
	addButton->setMinimumWidth(1); // fitHead says it in fewer words, rather than cut the heading
	connect(addButton, &QToolButton::clicked, this, &MetadataPanel::openAddMenu);
	head->addWidget(addButton);
	v->addWidget(headRow);

	summary = new MetadataSummary;
	connect(summary, &QAbstractButton::clicked, this, [this]() {
		focusKey = summary->clickedKey;
		setOpen(true);
	});
	v->addWidget(summary);

	emptyNote = ui::muted(tr("Details saved with each stream, such as the event or the location."));
	emptyNote->setWordWrap(true);
	v->addWidget(emptyNote);

	auto *rowsHost = new QWidget;
	rowsHost->setObjectName(QStringLiteral("metadataRows"));
	rowsLayout = new QVBoxLayout(rowsHost);
	rowsLayout->setContentsMargins(0, 2, 0, 0);
	rowsLayout->setSpacing(10);
	v->addWidget(rowsHost);

	// Open, under the last field: back to the one line.
	closeButton = new QPushButton(tr("Close"));
	closeButton->setProperty("role", "secondary");
	closeButton->setCursor(Qt::PointingHandCursor);
	closeButton->setToolTip(tr("Fold the fields to one line"));
	connect(closeButton, &QPushButton::clicked, this, [this]() {
		setOpen(false);
		summary->setFocus(Qt::OtherFocusReason);
	});
	auto *closeRow = new QHBoxLayout;
	closeRow->setContentsMargins(0, 6, 0, 0);
	closeRow->addStretch(1);
	closeRow->addWidget(closeButton);
	closeRow->addStretch(1);

	// New field: its name, its type, and the choices for a choice field.
	newForm = new QFrame;
	newForm->setProperty("role", "section");
	auto *fv = new QVBoxLayout(newForm);
	fv->setContentsMargins(12, 10, 12, 12);
	fv->setSpacing(8);
	fv->addWidget(ui::eyebrow(tr("New field")));
	newName = new QLineEdit;
	newName->setPlaceholderText(tr("Name, such as Speaker or Series"));
	newName->setMaxLength(60);
	fv->addWidget(newName);
	newType = new QComboBox;
	builtInTypes();
	ui::polishFields(newType);
	fv->addWidget(newType);
	newTypeNote = ui::muted();
	newTypeNote->setWordWrap(true);
	newTypeNote->hide();
	fv->addWidget(newTypeNote);
	newOptions = new QLineEdit;
	newOptions->setPlaceholderText(tr("Choices, separated by commas"));
	newOptions->hide();
	fv->addWidget(newOptions);
	connect(newType, &QComboBox::currentIndexChanged, this, [this]() {
		showTypeNote();
		const QString t = newType->currentData().toString();
		if (typeHasOptions.contains(t)) {
			newOptions->setVisible(typeHasOptions.value(t));
			return;
		}
		newOptions->setVisible(t == "choice" || t == "multi_choice");
	});
	newError = ui::muted();
	newError->setProperty("tone", "error");
	newError->setWordWrap(true);
	newError->hide();
	fv->addWidget(newError);
	auto *buttons = new ui::FoldingRow; // one over the other where both are too wide
	buttons->box()->setSpacing(8);
	auto *cancel = ui::linkButton(tr("Cancel"), nullptr, "muted");
	connect(cancel, &QToolButton::clicked, this, [this]() { newForm->hide(); });
	buttons->box()->addWidget(cancel, 1, Qt::AlignRight);
	buttons->setRoom(cancel, ui::FoldingRow::HINT);
	newCreate = new QPushButton(tr("Add field"));
	newCreate->setProperty("role", "secondary");
	newCreate->setCursor(Qt::PointingHandCursor);
	connect(newCreate, &QPushButton::clicked, this, &MetadataPanel::createField);
	connect(newName, &QLineEdit::returnPressed, this, &MetadataPanel::createField);
	buttons->box()->addWidget(newCreate);
	buttons->setRoom(newCreate, ui::FoldingRow::HINT);
	fv->addWidget(buttons);
	newForm->hide();
	v->addWidget(newForm);
	v->addLayout(closeRow);

	showBroadcast();
}

namespace {
// Runs done when the widget it watches loses the focus.
class OnFocusOut : public QObject {
public:
	OnFocusOut(QObject *parent, std::function<void()> done) : QObject(parent), done(std::move(done)) {}

protected:
	bool eventFilter(QObject *, QEvent *event) override
	{
		if (event->type() == QEvent::FocusOut)
			done();
		return false;
	}

private:
	std::function<void()> done;
};
} // namespace

QString MetadataPanel::humanize(const QString &key)
{
	QString out;
	for (int i = 0; i < key.size(); i++) {
		const QChar c = key.at(i);
		if (c == '_' || c == '-') {
			out += ' ';
			continue;
		}
		if (i > 0 && c.isUpper() && key.at(i - 1).isLower())
			out += ' ';
		out += out.isEmpty() ? c.toUpper() : c.toLower();
	}
	return out.simplified();
}

void MetadataPanel::reload()
{
	const int ask = ++loadAsk;
	api->get("/v1/metadata-fields", [this, ask](int, const QJsonDocument &doc, const QString &error) {
		if (ask != loadAsk)
			return;
		if (!error.isEmpty())
			return; // the rows keep their plain text boxes
		fields.clear();
		counted = false;
		allUses.clear();
		for (const QJsonValue v : doc.object().value("fields").toArray()) {
			const QJsonObject o = v.toObject();
			Field f;
			f.id = o.value("id").toString();
			f.key = o.value("key").toString();
			f.label = o.value("label").toString();
			f.type = o.value("type").toString();
			f.system = o.value("system").toBool();
			for (const QJsonValue opt : o.value("options").toArray())
				f.options << opt.toString();
			f.capture = metadata::captureOf(f.key, f.type, o.value("capture").toString());
			f.description = o.value("description").toString().simplified();
			f.iconSvg = o.value("iconSvg").toString();
			if (o.value("uses").isDouble()) {
				counted = true;
				allUses.insert(f.key, o.value("uses").toInt());
			}
			if (!f.key.isEmpty())
				fields << f;
		}
		fieldsLoaded = true;
		loadedAt = QDateTime::currentMSecsSinceEpoch();
		dropExternal();
		// An API from before them has neither (asked, each would be a 404).
		if (counted) {
			loadValues();
			loadTypes();
		}
		// Rows kept before the field's type was known (or of a field since
		// renamed or changed) take its editor.
		rebuildUnlessTyping();
	});
	api->get(QStringLiteral("/v1/transcriptions?limit=%1").arg(RECENT),
		 [this, ask](int, const QJsonDocument &doc, const QString &error) {
			 if (ask != loadAsk || !error.isEmpty())
				 return;
			 pastValues.clear();
			 uses.clear();
			 pastSystem.clear();
			 auto note = [this](const QString &key, const QJsonValue &v, bool system) {
				 if (metadata::blank(v))
					 return;
				 uses[key]++;
				 pastSystem.insert(key, system);
				 QStringList &list = pastValues[key];
				 const QJsonArray items = v.isArray() ? v.toArray() : QJsonArray{v};
				 for (const QJsonValue item : items) {
					 const QString t = metadata::text(item);
					 if (!t.isEmpty() && !list.contains(t))
						 list << t;
				 }
			 };
			 for (const QJsonValue t : doc.object().value("transcriptions").toArray()) {
				 const QJsonObject m = t.toObject().value("metadata").toObject();
				 for (auto it = m.begin(); it != m.end(); ++it) {
					 if (it.key() == QLatin1String("custom")) {
						 const QJsonObject c = it.value().toObject();
						 for (auto ct = c.begin(); ct != c.end(); ++ct)
							 note(ct.key(), ct.value(), false);
					 } else {
						 note(it.key(), it.value(), true);
					 }
				 }
			 }
			 rebuildUnlessTyping(); // the values offered as you type
		 });
}

// The types a new field can be, as VocalStack lists them (their names,
// what each is for, their icons); the list above when it does not.
void MetadataPanel::loadTypes()
{
	const int ask = loadAsk;
	api->get("/v1/metadata-field-types", [this, ask](int, const QJsonDocument &doc, const QString &error) {
		if (ask != loadAsk || !error.isEmpty())
			return;
		const QJsonArray types = doc.object().value("types").toArray();
		if (types.isEmpty())
			return;
		const QString was = newType->currentData().toString();
		const QColor ink(ui::Theme::of(this).muted);
		const qreal dpr = devicePixelRatioF();
		QSignalBlocker quiet(newType);
		newType->clear();
		typeHasOptions.clear();
		for (const QJsonValue v : types) {
			const QJsonObject o = v.toObject();
			const QString type = o.value("type").toString();
			if (type.isEmpty())
				continue;
			typeHasOptions.insert(type, o.value("hasOptions").toBool());
			const QPixmap icon = tinted_icon(o.value("iconSvg").toString(), ink, 16, dpr);
			newType->addItem(icon.isNull() ? QIcon() : QIcon(icon),
					 o.value("label").toString(type), type);
			const QString about = o.value("description").toString();
			newType->setItemData(newType->count() - 1, about, Qt::ToolTipRole);
			newType->setItemData(newType->count() - 1, about, Qt::UserRole + 1);
		}
		const int keep = newType->findData(was);
		newType->setCurrentIndex(keep >= 0 ? keep : 0);
		newOptions->setVisible(typeHasOptions.value(newType->currentData().toString()));
		showTypeNote();
	});
}

void MetadataPanel::builtInTypes()
{
	QSignalBlocker quiet(newType);
	newType->clear();
	typeHasOptions.clear();
	for (const auto &t : TYPES)
		newType->addItem(tr(t.label), QString::fromLatin1(t.type));
	newType->setCurrentIndex(0);
	if (newOptions)
		newOptions->hide();
	if (newTypeNote)
		newTypeNote->hide();
}

void MetadataPanel::showTypeNote()
{
	const QString about = newType->currentData(Qt::UserRole + 1).toString();
	newTypeNote->setText(about);
	newTypeNote->setVisible(!about.isEmpty());
}

// The values each field picked from has been given, most used first.
// Not there (an API from before it, or a key that reaches only its own
// transcriptions): those recent transcriptions have stay.
void MetadataPanel::loadValues()
{
	const int ask = loadAsk;
	for (const Field &f : fields) {
		if (f.capture != QLatin1String("pick") || f.type == QLatin1String("boolean"))
			continue;
		const QString id = f.id.isEmpty() ? f.key : f.id;
		const QString key = f.key;
		api->get("/v1/metadata-fields/" + QString::fromLatin1(QUrl::toPercentEncoding(id)) + "/values?limit=100",
			 [this, ask, key](int, const QJsonDocument &doc, const QString &error) {
				 if (ask != loadAsk || !error.isEmpty())
					 return;
				 QStringList list;
				 for (const QJsonValue v : doc.object().value("values").toArray()) {
					 const QString t = metadata::text(v.toObject().value("value"));
					 if (!t.isEmpty() && !list.contains(t, Qt::CaseInsensitive))
						 list << t;
				 }
				 values.insert(key, list);
				 rebuildUnlessTyping();
			 });
	}
}

// Another program writes these: a value kept for one from before is let go,
// not sent unseen.
void MetadataPanel::dropExternal()
{
	const qsizetype before = rows.size();
	rows.erase(std::remove_if(rows.begin(), rows.end(),
				  [this](const metadata::Row &r) { return captureOf(r.key) == QLatin1String("external"); }),
		   rows.end());
	if (rows.size() != before)
		save();
}

void MetadataPanel::follow()
{
	if (settings->broadcastId != shownBroadcast)
		showBroadcast();
}

void MetadataPanel::reset()
{
	loadAsk++; // the last workspace's answers still on their way are dropped
	fields.clear();
	fieldsLoaded = false;
	loadedAt = 0;
	counted = false;
	pastValues.clear();
	uses.clear();
	allUses.clear();
	values.clear();
	pastSystem.clear();
	builtInTypes();
}

void MetadataPanel::commitPending()
{
	QWidget *f = QApplication::focusWidget();
	if (f && rowsLayout->parentWidget()->isAncestorOf(f))
		f->clearFocus(); // its box keeps what it holds, as on leaving it
}

QString MetadataPanel::captureOf(const QString &key) const
{
	for (const Field &f : fields)
		if (f.key == key)
			return f.capture;
	return metadata::captureOf(key, QString(), QString());
}

int MetadataPanel::usesOf(const QString &key) const
{
	return counted ? allUses.value(key) : uses.value(key);
}

void MetadataPanel::showBroadcast()
{
	shownBroadcast = settings->broadcastId;
	rows = metadata::rowsFor(settings->metadata, shownBroadcast);
	if (fieldsLoaded)
		dropExternal();
	newForm->hide();
	rebuild();
}

MetadataPanel::Field MetadataPanel::fieldOf(const QString &key, bool system) const
{
	for (const Field &f : fields)
		if (f.key == key)
			return f;
	Field f;
	f.key = key;
	f.system = system;
	f.label = humanize(key);
	f.type = key == QLatin1String("episode") ? QStringLiteral("number") : QStringLiteral("text");
	f.capture = metadata::captureOf(key, f.type, QString());
	return f;
}

void MetadataPanel::save()
{
	settings->metadata = metadata::withRows(settings->metadata, shownBroadcast, rows);
	settings->save();
	emit edited();
}

void MetadataPanel::setValue(const QString &key, const QJsonValue &v)
{
	for (int i = 0; i < rows.size(); i++) {
		metadata::Row &r = rows[i];
		if (r.key != key)
			continue;
		if (r.value == v)
			return;
		// A field used before, emptied: back to an open row, not kept.
		if (metadata::blank(v) && used(key))
			rows.removeAt(i);
		else
			r.value = v;
		save();
		showRemove(key, !metadata::blank(v) || !used(key));
		showSummary();
		return;
	}
	// An open row (a field used before) filled in: kept from now on.
	if (metadata::blank(v))
		return;
	rows.append({key, fieldOf(key, pastSystem.value(key)).system, v});
	save();
	showRemove(key, true);
	showSummary();
}

void MetadataPanel::showRemove(const QString &key, bool shown)
{
	if (QToolButton *b = removeButtons.value(key))
		b->setVisible(shown);
}

bool MetadataPanel::used(const QString &key) const
{
	return usesOf(key) > 0 && metadata::offered(key) && captureOf(key) != QLatin1String("external");
}

// The rows on screen: those kept for this broadcast, then, empty, every
// other field recent transcriptions have, the most used first.
QList<metadata::Row> MetadataPanel::shownRows() const
{
	QList<metadata::Row> out = rows;
	QStringList more;
	const QHash<QString, int> &count = counted ? allUses : uses;
	for (auto it = count.begin(); it != count.end(); ++it)
		if (used(it.key()) &&
		    std::none_of(rows.begin(), rows.end(), [&](const metadata::Row &r) { return r.key == it.key(); }))
			more << it.key();
	std::sort(more.begin(), more.end(), [this](const QString &a, const QString &b) {
		const int ua = usesOf(a), ub = usesOf(b);
		return ua != ub ? ua > ub : a < b;
	});
	for (const QString &key : more)
		out.append({key, fieldOf(key, pastSystem.value(key)).system, QJsonValue()});
	return out;
}

void MetadataPanel::removeRow(const QString &key)
{
	for (int i = 0; i < rows.size(); i++)
		if (rows[i].key == key) {
			rows.removeAt(i);
			save();
			// Out of the click that removed it: its button goes with it.
			QTimer::singleShot(0, this, &MetadataPanel::rebuild);
			return;
		}
}

void MetadataPanel::addField(const Field &f)
{
	for (const metadata::Row &r : rows)
		if (r.key == f.key)
			return;
	rows.append({f.key, f.system, QJsonValue()});
	focusKey = f.key;
	save();
	// Folded, it opens, at the new row.
	if (!foldButton->isChecked()) {
		foldButton->setChecked(true);
		return; // setOpen rebuilt
	}
	rebuild();
}

QWidget *MetadataPanel::makeEditor(const Field &f, const QJsonValue &value)
{
	const QString key = f.key;
	if (f.type == "boolean") {
		auto *sw = new ui::Segmented;
		sw->addOption(tr("Yes"), true);
		sw->addOption(tr("No"), false);
		if (value.isBool())
			sw->setValue(value.toBool());
		connect(sw, &ui::Segmented::changed, this,
			[this, key](const QVariant &v) { setValue(key, QJsonValue(v.toBool())); });
		return sw;
	}

	// Typed fresh each time: a box, no values offered; long text, a few
	// lines.
	const bool typed = f.capture == QLatin1String("type") && f.type != QLatin1String("choice") &&
			   f.type != QLatin1String("multi_choice");
	if (typed && f.type == QLatin1String("long_text")) {
		auto *edit = new QPlainTextEdit;
		edit->setPlainText(metadata::text(value));
		edit->setPlaceholderText(tr("Type a value"));
		edit->setTabChangesFocus(true);
		edit->setFixedHeight(edit->fontMetrics().lineSpacing() * 3 + 16);
		// Kept when you leave it, not at every key (live, each change is sent).
		edit->installEventFilter(new OnFocusOut(edit, [this, key, edit]() {
			const QString t = edit->toPlainText().trimmed();
			setValue(key, t.isEmpty() ? QJsonValue() : QJsonValue(t));
		}));
		return edit;
	}

	// The rest: a list to open (the field's choices, then the values used
	// before, the most used first), and a box to type in, which offers those
	// that match as you type; something new is taken as typed. A field typed
	// fresh each time offers only its choices.
	QStringList words = f.options;
	if (!typed)
		for (const QString &p : values.contains(key) ? values.value(key) : pastValues.value(key))
			if (!words.contains(p, Qt::CaseInsensitive))
				words << p;
	QComboBox *box = nullptr;
	QLineEdit *e = nullptr;
	if (typed) {
		e = new QLineEdit(metadata::text(value));
	} else {
		box = new QComboBox;
		box->setEditable(true);
		box->setInsertPolicy(QComboBox::NoInsert);
		box->addItems(words);
		box->setCurrentIndex(-1);
		box->setEditText(metadata::text(value));
		box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		box->setMinimumContentsLength(6);
		box->setMaxVisibleItems(10);
		auto *c = new QCompleter(words, box);
		c->setCaseSensitivity(Qt::CaseInsensitive);
		c->setFilterMode(Qt::MatchContains);
		c->setCompletionMode(QCompleter::PopupCompletion);
		box->setCompleter(c);
		ui::polishFields(box);
		e = box->lineEdit();
	}
	QWidget *host = box ? static_cast<QWidget *>(box) : e;
	const QString type = f.type;
	QString hint = words.isEmpty() ? tr("Type a value") : tr("Choose or type");
	if (type == "number") {
		auto *val = new QDoubleValidator(host);
		val->setNotation(QDoubleValidator::StandardNotation);
		e->setValidator(val);
	} else if (type == "date" || type == "datetime") {
		e->setValidator(new QRegularExpressionValidator(
			QRegularExpression(QStringLiteral(R"(\d{0,4}(-\d{0,2}(-\d{0,2}([ T]\d{0,2}(:\d{0,2}(:\d{0,2})?)?)?)?)?.*)")), host));
		if (words.isEmpty())
			hint = type == "date" ? tr("YYYY-MM-DD") : tr("YYYY-MM-DD HH:MM");
	} else if (type == "link" && words.isEmpty()) {
		hint = QStringLiteral("https://");
	} else if (type == "multi_choice") {
		hint = words.isEmpty() ? tr("Separated by commas") : tr("Choose or type, several with commas");
	}
	e->setPlaceholderText(hint);

	auto commit = [this, key, e, host, type]() {
		const QString t = e->text().trimmed();
		if (t.isEmpty()) {
			setValue(key, QJsonValue());
			return;
		}
		if (type == "number") {
			bool ok = false;
			double n = QLocale().toDouble(t, &ok);
			if (!ok)
				n = t.toDouble(&ok);
			setValue(key, ok ? QJsonValue(n) : QJsonValue());
			return;
		}
		if (type == "date" || type == "datetime") {
			if (type == "datetime") {
				QDateTime d = QDateTime::fromString(t, Qt::ISODate);
				if (!d.isValid())
					d = QDateTime::fromString(t, QStringLiteral("yyyy-MM-dd HH:mm"));
				if (d.isValid()) {
					setValue(key, QJsonValue(d.toOffsetFromUtc(d.offsetFromUtc()).toString(Qt::ISODate)));
					return;
				}
			}
			const QDate day = QDate::fromString(t.left(10), Qt::ISODate);
			host->setProperty("invalid", !day.isValid());
			ui::repolish(host);
			if (day.isValid())
				setValue(key, QJsonValue(day.toString(Qt::ISODate)));
			return;
		}
		if (type == "multi_choice") {
			QJsonArray list;
			for (const QString &part : comma_parts(t))
				if (!part.trimmed().isEmpty() && !list.contains(part.trimmed()))
					list.append(part.trimmed());
			setValue(key, list.isEmpty() ? QJsonValue() : QJsonValue(list));
			return;
		}
		setValue(key, QJsonValue(t));
	};
	if (box && type == "multi_choice") {
		// A choice picked from the list joins those typed already.
		const QString before = metadata::text(value);
		connect(box, &QComboBox::activated, this, [box, commit](int index) {
			const QString picked = box->itemText(index);
			QStringList now;
			for (const QString &p : comma_parts(box->property("typed").toString()))
				if (!p.trimmed().isEmpty())
					now << p.trimmed();
			if (!now.contains(picked))
				now << picked;
			box->setEditText(now.join(QStringLiteral(", ")));
			box->setProperty("typed", box->currentText());
			commit();
		});
		box->setProperty("typed", before);
		connect(e, &QLineEdit::textEdited, box, [box](const QString &t) { box->setProperty("typed", t); });
	} else if (box) {
		connect(box, &QComboBox::activated, this, commit);
	}
	connect(e, &QLineEdit::editingFinished, this, commit);
	return host;
}

// Not under someone typing in a row: the next rebuild has it.
void MetadataPanel::rebuildUnlessTyping()
{
	QWidget *f = QApplication::focusWidget();
	if (f && rowsLayout->parentWidget()->isAncestorOf(f))
		return;
	rebuild();
}

void MetadataPanel::rebuild()
{
	while (QLayoutItem *item = rowsLayout->takeAt(0)) {
		if (QWidget *w = item->widget())
			w->deleteLater();
		delete item;
	}
	removeButtons.clear();
	const QList<metadata::Row> shown = shownRows();
	emptyNote->setVisible(shown.isEmpty() && newForm->isHidden());
	QWidget *focus = nullptr;
	for (const metadata::Row &r : shown) {
		const Field f = fieldOf(r.key, r.system);
		auto *row = new QWidget;
		auto *rv = new QVBoxLayout(row);
		rv->setContentsMargins(0, 0, 0, 0);
		rv->setSpacing(ui::GAP_LABEL);
		// The name, and on its right ✕: it takes a value away, or a field
		// added by hand (a field used before stays open, empty). Above the
		// box, so the boxes take the whole width.
		auto *top = new QHBoxLayout;
		top->setContentsMargins(0, 0, 0, 0);
		top->setSpacing(6);
		const QPixmap icon =
			tinted_icon(f.iconSvg, QColor(ui::Theme::of(this).muted), 14, devicePixelRatioF());
		if (!icon.isNull()) {
			auto *mark = new QLabel;
			mark->setPixmap(icon);
			mark->setFixedSize(14, 14);
			mark->setToolTip(f.description);
			top->addWidget(mark, 0, Qt::AlignVCenter);
		}
		QLabel *name = ui::muted(f.label);
		name->setToolTip(f.description);
		top->addWidget(name, 1);
		auto *remove = new QToolButton;
		remove->setText(QStringLiteral("✕"));
		remove->setProperty("role", "dismiss");
		remove->setFixedSize(20, 20);
		remove->setCursor(Qt::PointingHandCursor);
		const bool isUsed = used(r.key), kept = !metadata::blank(r.value) || !isUsed;
		const QString what = isUsed ? tr("Clear %1").arg(f.label) : tr("Remove %1").arg(f.label);
		remove->setToolTip(what);
		remove->setAccessibleName(what);
		const QString key = r.key;
		connect(remove, &QToolButton::clicked, this, [this, key]() { removeRow(key); });
		// Hidden, it keeps its height, so the name does not move.
		QSizePolicy keep = remove->sizePolicy();
		keep.setRetainSizeWhenHidden(true);
		remove->setSizePolicy(keep);
		remove->setVisible(kept);
		removeButtons.insert(key, remove);
		top->addWidget(remove, 0, Qt::AlignVCenter);
		rv->addLayout(top);
		QWidget *editor = makeEditor(f, r.value);
		editor->setAccessibleName(f.label);
		rv->addWidget(editor);
		// What the field is for, as VocalStack words it.
		if (!f.description.isEmpty()) {
			QLabel *help = ui::muted(f.description);
			help->setWordWrap(true);
			QFont small = help->font();
			ui::scaleFont(small, 0.9);
			help->setFont(small);
			rv->addWidget(help);
		}
		rowsLayout->addWidget(row);
		if (r.key == focusKey)
			focus = editor;
	}
	focusKey.clear();
	showFolded();
	if (focus)
		QTimer::singleShot(0, focus, [focus]() { focus->setFocus(Qt::OtherFocusReason); });
}

void MetadataPanel::setOpen(bool open)
{
	if (settings->metadataOpen != open) {
		settings->metadataOpen = open;
		settings->save();
	}
	if (foldButton->isChecked() != open) {
		foldButton->setChecked(open); // comes back here
		return;
	}
	// Opened at a field: its editor takes the focus.
	if (open && !focusKey.isEmpty()) {
		rebuild();
		return;
	}
	focusKey.clear();
	showFolded();
}

// The rows, or the line that sums them up; neither while there are none.
void MetadataPanel::showFolded()
{
	// count(), not isEmpty(): rows just made are not shown yet, and Qt
	// takes a layout of unshown widgets as empty.
	const bool any = rowsLayout->count() > 0, open = foldButton->isChecked();
	foldButton->setVisible(any && open);
	foldButton->setToolTip(tr("Fold the fields to one line"));
	addButton->setVisible(open || !any);
	closeButton->setVisible(any && open);
	rowsLayout->parentWidget()->setVisible(open || !any);
	summary->setVisible(any && !open);
	showSummary();
	fitHead();
}

void MetadataPanel::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	fitHead();
}

// + Add field in full where the heading's line has room for it beside the
// heading (and the chevron, while the fields are open); in a narrower dock
// + Add, then + alone. The tooltip says the rest.
void MetadataPanel::fitHead()
{
	if (!headRow || !addButton)
		return;
	const int gap = headRow->layout()->spacing();
	int room = width() - headName->sizeHint().width() - gap;
	if (!foldButton->isHidden())
		room -= foldButton->width() + gap;
	const int chrome = ui::chromeWidth(addButton);
	QString words;
	for (const QString &form : {tr("+ Add field"), tr("+ Add"), QStringLiteral("+")}) {
		words = form;
		if (ui::wordsWidth(addButton, form) + chrome <= room)
			break;
	}
	if (addButton->text() != words)
		addButton->setText(words);
}

// Filled in first, as they are sent; then those left empty.
void MetadataPanel::showSummary()
{
	QList<MetadataSummary::Item> filled, empty;
	for (const metadata::Row &r : shownRows()) {
		const Field f = fieldOf(r.key, r.system);
		QString value = r.value.isBool() ? (r.value.toBool() ? tr("Yes") : tr("No")) : metadata::text(r.value);
		value = value.simplified();
		(value.isEmpty() ? empty : filled).append({r.key, f.label, value});
	}
	summary->setItems(filled + empty);
}

void MetadataPanel::openAddMenu()
{
	if (!fieldsLoaded || QDateTime::currentMSecsSinceEpoch() - loadedAt > FRESH_MS)
		reload();
	auto *menu = new QMenu(this);
	menu->setAttribute(Qt::WA_DeleteOnClose);
	ui::styleMenu(menu, this);

	QList<Field> open;
	for (const Field &f : fields) {
		if (!metadata::offered(f.key) || f.capture == QLatin1String("external"))
			continue;
		const bool shown = std::any_of(rows.begin(), rows.end(),
					       [&](const metadata::Row &r) { return r.key == f.key; });
		if (!shown && !used(f.key))
			open << f;
	}
	// Those used before are open on the panel already: the rest, in the
	// workspace's order.
	if (!fieldsLoaded) {
		menu->addAction(tr("Loading fields…"))->setEnabled(false);
	} else if (open.isEmpty()) {
		menu->addAction(tr("Every field is on the panel"))->setEnabled(false);
	} else {
		menu->addSection(tr("Fields"));
		for (const Field &f : open) {
			QAction *a = menu->addAction(f.label);
			connect(a, &QAction::triggered, this, [this, f]() { addField(f); });
		}
	}
	menu->addSeparator();
	connect(menu->addAction(tr("New field…")), &QAction::triggered, this, &MetadataPanel::openNewField);
	menu->popup(addButton->mapToGlobal(QPoint(addButton->width(), addButton->height() + 2)) -
		    QPoint(menu->sizeHint().width(), 0));
}

void MetadataPanel::openNewField()
{
	newName->clear();
	newOptions->clear();
	newType->setCurrentIndex(0);
	newError->hide();
	newCreate->setEnabled(true);
	newForm->show();
	emptyNote->hide();
	newName->setFocus(Qt::OtherFocusReason);
}

void MetadataPanel::createField()
{
	const QString label = newName->text().simplified();
	if (label.isEmpty()) {
		newName->setFocus();
		return;
	}
	for (const Field &f : fields)
		if (f.label.compare(label, Qt::CaseInsensitive) == 0) {
			// The workspace has it already: that one.
			newForm->hide();
			addField(f);
			return;
		}
	const QString type = newType->currentData().toString();
	QJsonObject body{{"label", label}, {"type", type}};
	const bool hasOptions = typeHasOptions.contains(type) ? typeHasOptions.value(type)
							      : type == "choice" || type == "multi_choice";
	if (hasOptions) {
		QJsonArray opts;
		for (const QString &o : comma_parts(newOptions->text()))
			if (!o.trimmed().isEmpty() && !opts.contains(o.trimmed()))
				opts.append(o.trimmed());
		body.insert("options", opts);
	}
	newCreate->setEnabled(false);
	newError->hide();
	QPointer<MetadataPanel> self(this);
	api->post("/v1/metadata-fields", body, QUuid::createUuid().toString(QUuid::WithoutBraces),
		  [self](int, const QJsonDocument &doc, const QString &error) {
			  if (!self)
				  return;
			  self->newCreate->setEnabled(true);
			  if (!error.isEmpty()) {
				  self->newError->setText(error);
				  self->newError->show();
				  return;
			  }
			  const QJsonObject o = doc.object();
			  Field f;
			  f.id = o.value("id").toString();
			  f.key = o.value("key").toString();
			  f.label = o.value("label").toString();
			  f.type = o.value("type").toString();
			  f.system = o.value("system").toBool();
			  for (const QJsonValue opt : o.value("options").toArray())
				  f.options << opt.toString();
			  f.capture = metadata::captureOf(f.key, f.type, o.value("capture").toString());
			  f.description = o.value("description").toString().simplified();
			  f.iconSvg = o.value("iconSvg").toString();
			  if (f.key.isEmpty())
				  return;
			  self->fields << f;
			  self->newForm->hide();
			  self->addField(f);
		  });
}
