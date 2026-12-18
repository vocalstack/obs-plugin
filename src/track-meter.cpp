#include "track-meter.hpp"

#include "ui.hpp"

#include <obs.h>

#include <QPainter>
#include <QPainterPath>

#include <cmath>

static const double FLOOR_DB = MeterLogic::FLOOR_DB;

static double to_db(float amplitude)
{
	return amplitude > 0.0f ? qMax(FLOOR_DB, 20.0 * std::log10(double(amplitude))) : FLOOR_DB;
}

TrackReader::TrackReader(QObject *parent) : QObject(parent)
{
	timer.setInterval(50);
	connect(&timer, &QTimer::timeout, this, &TrackReader::tick);
}

TrackReader::~TrackReader()
{
	setTrack(0);
}

void TrackReader::setTrack(int track)
{
	if (track == current)
		return;
	audio_t *audio = obs_get_audio();
	if (current && audio)
		audio_output_disconnect(audio, size_t(current - 1), &TrackReader::onAudio, this);
	current = 0;
	timer.stop();
	loudest.store(0.0f);
	const bool wasFlat = logic.flat;
	logic.reset();
	if (wasFlat)
		emit flatChanged(false);
	if (track < 1 || track > 6 || !audio)
		return;
	const audio_output_info *info = audio_output_get_info(audio);
	if (!info)
		return;
	// Float planar, as OBS mixes: the samples as they are.
	audio_convert_info conv = {};
	conv.samples_per_sec = info->samples_per_sec;
	conv.format = AUDIO_FORMAT_FLOAT_PLANAR;
	conv.speakers = info->speakers;
	channels = audio_output_get_channels(audio);
	if (!audio_output_connect(audio, size_t(track - 1), &conv, &TrackReader::onAudio, this))
		return;
	current = track;
	timer.start();
}

// The audio thread: the loudest sample since the dock last looked.
void TrackReader::onAudio(void *param, size_t, struct audio_data *data)
{
	auto *self = static_cast<TrackReader *>(param);
	float top = 0.0f;
	for (size_t ch = 0; ch < self->channels && ch < MAX_AV_PLANES; ch++) {
		const float *s = reinterpret_cast<const float *>(data->data[ch]);
		if (!s)
			continue;
		for (uint32_t i = 0; i < data->frames; i++)
			top = std::max(top, std::fabs(s[i]));
	}
	float was = self->loudest.load(std::memory_order_relaxed);
	while (top > was && !self->loudest.compare_exchange_weak(was, top, std::memory_order_relaxed)) {
	}
}

void TrackReader::tick()
{
	if (logic.step(to_db(loudest.exchange(0.0f, std::memory_order_relaxed)), 50))
		emit flatChanged(logic.flat);
	emit changed();
}

TrackSources TrackSources::of(int track)
{
	TrackSources t;
	if (track < 1 || track > 6)
		return t;
	const uint32_t bit = 1u << uint32_t(track - 1);
	struct Walk {
		uint32_t bit;
		TrackSources *t;
	} walk{bit, &t};
	obs_enum_sources(
		[](void *param, obs_source_t *src) {
			auto *w = static_cast<Walk *>(param);
			if (!(obs_source_get_output_flags(src) & OBS_SOURCE_AUDIO))
				return true;
			if (!(obs_source_get_audio_mixers(src) & w->bit) || !obs_source_active(src))
				return true;
			const QString name = QString::fromUtf8(obs_source_get_name(src));
			(obs_source_muted(src) ? w->t->muted : w->t->names) << name;
			return true;
		},
		&walk);
	if (t.names.isEmpty() && t.muted.isEmpty())
		t.cause = Cause::None;
	else if (t.names.isEmpty())
		t.cause = Cause::Muted;
	return t;
}

TrackMeterBar::TrackMeterBar(TrackReader *reader_, QWidget *parent) : QWidget(parent), reader(reader_)
{
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setFixedHeight(6);
	connect(reader, &TrackReader::changed, this, qOverload<>(&QWidget::update));
	connect(reader, &TrackReader::flatChanged, this, qOverload<>(&QWidget::update));
}

// As OBS's own mixer meter (its default colours): green to −20 dB, yellow
// to −9 dB, red above, dim behind; a peak mark; square ends. After 5 s of
// silence the empty meter turns amber.
void TrackMeterBar::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	const QRectF r = rect();
	auto x = [&](double db) { return r.left() + r.width() * (qBound(FLOOR_DB, db, 0.0) - FLOOR_DB) / -FLOOR_DB; };
	struct Zone {
		double from, to;
		QColor on, dim;
	} zones[] = {{FLOOR_DB, -20.0, QColor(0x4c, 0xff, 0x4c), QColor(0x26, 0x7f, 0x26)},
		     {-20.0, -9.0, QColor(0xff, 0xff, 0x4c), QColor(0x7f, 0x7f, 0x26)},
		     {-9.0, 0.0, QColor(0xff, 0x4c, 0x4c), QColor(0x7f, 0x26, 0x26)}};
	const bool reading = reader->track() != 0;
	if (reading && reader->flat()) {
		p.fillRect(r, QColor(ui::Theme::of(this).warn));
		return;
	}
	const double level = reading ? reader->level() : FLOOR_DB;
	for (const Zone &z : zones) {
		const QRectF zone(QPointF(x(z.from), r.top()), QPointF(x(z.to), r.bottom()));
		p.fillRect(zone, reading ? z.dim : QColor(z.dim.red(), z.dim.green(), z.dim.blue(), 90));
		if (level > z.from)
			p.fillRect(QRectF(QPointF(x(z.from), r.top()), QPointF(x(qMin(level, z.to)), r.bottom())), z.on);
	}
	if (reading && reader->peak() > FLOOR_DB + 1.0) {
		const double pk = reader->peak();
		const QColor mark = pk > -9.0 ? zones[2].on : pk > -20.0 ? zones[1].on : zones[0].on;
		p.fillRect(QRectF(qMin(x(pk), r.right() - 2.0), r.top(), 2.0, r.height()), mark);
	}
}
