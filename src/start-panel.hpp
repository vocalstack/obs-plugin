#pragma once

#include "start-view.hpp"

#include <QAbstractButton>
#include <QString>
#include <QWidget>

class QLabel;
class QPushButton;
class QToolButton;
class QVBoxLayout;

// The bottom of the dock: how transcription starts and where it is. One
// 40 px row, the one strong thing here, and under it a quiet "Start with
// OBS" switch:
//
//   Manually, idle   [        Start transcribing        ]   (the primary pill)
//   With OBS, idle   (  ◉ Waiting for OBS to go live   Start now )
//   Starting         (  ◌ Connecting…                   [■ Stop] )
//   Live             (  ● LIVE  12:34                   [■ Stop] )
//   Stopping         (  ◌ Stopping… )
//                    ○ Start with OBS
//
// then the dock's own notes (addNote), if any. The row is a filled well
// without a border (a tint of its tone) wherever it is not the button, so
// there is one shape and no outline stacked on another. Every idle and
// running state is the same height, in both modes. The mode is
// settings.followObs: the switch shows it and says when it changes.
class StartPanel : public QWidget {
	Q_OBJECT

public:
	explicit StartPanel(QWidget *parent = nullptr);

	void setFollow(bool on); // no followChanged
	bool follow() const { return following; }
	void setPhase(startview::Phase p);
	void setObsBusy(bool on);
	// An unsupported version: Start is disabled, `why` its tooltip.
	void setBlocked(bool on, const QString &why = QString());
	// While running: "live", "warn" or "error", and the seconds since going
	// live (-1 while connecting).
	void setLive(const char *level, long long secs);
	// A note under the panel (the dock's errors and links).
	void addNote(QWidget *w);

signals:
	void followChanged(bool on);
	// Both mean Dock::toggle: Start transcribing or Start now; Stop.
	void startClicked();
	void stopClicked();

protected:
	bool eventFilter(QObject *o, QEvent *e) override;

private:
	void refresh();
	void fitTitle(); // the long "Waiting for OBS to go live", or the short one
	void syncNotes(); // the notes' gap only while one shows

	class Well;
	class Beacon;
	class ModeSwitch;

	bool following = true, obsBusy = false, blocked = false;
	startview::Phase phase = startview::Phase::Idle;
	QString level = QStringLiteral("live"), blockedWhy;
	long long secs = -1;

	ModeSwitch *mode;
	QPushButton *startButton;
	Well *well;
	Beacon *beacon;
	QLabel *title, *clockLabel;
	QToolButton *startNow;
	QPushButton *stopButton;
	QWidget *notesBox;
	QVBoxLayout *notes;
};
