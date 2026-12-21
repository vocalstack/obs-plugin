#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

class QDialog;
class QWidget;

namespace ui {

// A language the picker offers, or one of its pinned choices: what it
// says, its code ("" for Auto detect or Off) and its flag. A disabled one
// is shown greyed and can't be picked; `tooltip` says why (or anything
// else worth knowing about it).
struct LanguagePickerOption {
	QString name, code, flag;
	bool disabled = false;
	QString tooltip;
};

// What the picker opens with.
struct LanguagePickerSetup {
	QString title;
	// Over the grid, in a row: Auto detect, Off, a quick pick or two.
	QList<LanguagePickerOption> pinned;
	// Every language, in the order shown (by name).
	QList<LanguagePickerOption> languages;
	// The choice now, marked wherever it is; none when `hasCurrent` is
	// false (sources that disagree).
	QString current;
	bool hasCurrent = true;
	// Several at once: each language a checkbox, `chosen` those ticked
	// (in the order ticked), no pinned row; Done keeps them.
	bool multi = false;
	QStringList chosen;
};

// One language, chosen from all of them at once: a modal over `over` (the
// OBS window), its grid sized to the window and read down then across, a
// search over it that narrows it as you type (Enter takes the first
// found), the pinned choices above. A click on one calls `done` with its
// code and closes; Esc, ✕ or a click on the dimmed backdrop leave it as
// it was. Styled after `from` (the dock). Deletes itself.
QDialog *showLanguagePicker(QWidget *from, QWidget *over, const LanguagePickerSetup &setup,
			    const std::function<void(const QString &code)> &done);

// The same picker for several languages (`setup.multi`): a click ticks or
// unticks one, Enter in the search the first found, "N chosen" by the
// title, Clear, Cancel and Done under the grid. Done calls `done` with
// those ticked, in the order ticked (those not in the list kept); Cancel,
// Esc, ✕ or the backdrop leave it as it was.
QDialog *showMultiLanguagePicker(QWidget *from, QWidget *over, const LanguagePickerSetup &setup,
				 const std::function<void(const QStringList &chosen)> &done);

// The same picker, still open, with a new setup: the list that arrived
// after it opened. The search stays as typed.
void refreshLanguagePicker(QDialog *picker, const LanguagePickerSetup &setup);

} // namespace ui
