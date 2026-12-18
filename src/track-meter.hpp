#pragma once

#include "meter-logic.hpp"

#include <QElapsedTimer>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include <atomic>

// How loud OBS's audio track is: the raw mix of the track the dock sends to
// VocalStack (audio_output_connect, the same mix the encoder reads), not a
// source's own meter. The audio thread keeps the loudest sample since the
// last read; the Qt side reads it every 50 ms.
class TrackReader : public QObject {
	Q_OBJECT

public:
	explicit TrackReader(QObject *parent = nullptr);
	~TrackReader() override;

	// Track 1 to 6; 0 stops reading.
	void setTrack(int track);
	int track() const { return current; }

	// The level shown, in dBFS (−60 at the floor), falling ~20 dB/s; the
	// peak held for a second; and whether the track has been under −60 dBFS
	// for 5 s in a row (any sound over −50 dBFS ends that at once).
	double level() const { return logic.shown; }
	double peak() const { return logic.held; }
	bool flat() const { return logic.flat; }

signals:
	// Every 50 ms while reading.
	void changed();
	void flatChanged(bool flat);

private:
	static void onAudio(void *param, size_t mix, struct audio_data *data);
	void tick();

	int current = 0;
	std::atomic<float> loudest{0.0f};
	QTimer timer;
	MeterLogic logic;
	size_t channels = 0;
};

// Why a track is silent, the first that applies: nothing in OBS is on it,
// everything on it is muted, or it is just quiet. `names`: the sources on
// the track (unmuted first).
struct TrackSources {
	enum class Cause { None, Muted, Quiet } cause = Cause::Quiet;
	QStringList names, muted;
	static TrackSources of(int track);
};

// The level as a 6 px bar with a peak tick, in the theme's ok colour (warn
// while flat).
class TrackMeterBar : public QWidget {
	Q_OBJECT

public:
	explicit TrackMeterBar(TrackReader *reader, QWidget *parent = nullptr);
	QSize sizeHint() const override { return QSize(120, 6); }
	QSize minimumSizeHint() const override { return QSize(40, 6); }

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	TrackReader *reader;
};
