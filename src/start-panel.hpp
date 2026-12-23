#pragma once

#include "start-view.hpp"

#include <QAbstractButton>
#include <QString>
#include <QWidget>

class QLabel;
class QPushButton;
class QToolButton;
class QVBoxLayout;

// The bottom of the dock: how captions start and where they are. One
// 40 px row, the one strong thing here, and over it a quiet "Start with
// stream or recording" switch ("Start with OBS" in a narrow dock):
//
//                    ○ Start with stream or recording
//   Manually, idle   [          Start captions          ]   (the primary pill)
//   With OBS, idle   (  ◉ Waiting for OBS to stream or record   Start now )
//   Starting         (  ◌ Connecting…                   [■ Stop] )
//   Running          (  ● CAPTIONING  12:34             [■ Stop] )
//   Stopping         (  ◌ Stopping… )
//
// then what the dock puts under the row (addUnderRow: what viewers get)
// and its own notes (addNote), if any. The row is a filled well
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
	bool isBlocked() const { return blocked; }
	// While running: "live", "warn" or "error", and the seconds since going
	// live (-1 while connecting).
	void setLive(const char *level, long long secs);
	// While running: the row in a warning's colour, "warn" (amber) or
	// "error" (red), over its level (an error's red stays under amber);
	// empty for none. Only the colour changes: the words keep their
	// level's weight and spacing, so nothing in the row moves and its
	// height stays.
	void setAlert(const char *tone);
	// Directly under the row, in every state, above the notes.
	void addUnderRow(QWidget *w);
	// A note under the panel (the dock's errors and links).
	void addNote(QWidget *w);

signals:
	void followChanged(bool on);
	// Both mean Dock::toggle: Start captions or Start now; Stop.
	void startClicked();
	void stopClicked();

protected:
	bool eventFilter(QObject *o, QEvent *e) override;

private:
	void refresh();
	void fitTitle(); // the row's words, a shorter form of them, or none, as the well has room
	void syncNotes(); // the notes' gap only while one shows

	class Well;
	class Beacon;
	class ModeSwitch;

	bool following = true, obsBusy = false, blocked = false;
	startview::Phase phase = startview::Phase::Idle;
	QString level = QStringLiteral("live"), alert, blockedWhy;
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
