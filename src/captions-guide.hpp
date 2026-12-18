#pragma once

class QDialog;
class QWidget;

namespace ui {

// "How captions work": a modal over `over` (the OBS window; `from`'s window
// when null) that shows, in a drawn diagram and four cards, where each kind
// of caption goes and who sees it. Styled after `from` (the dock). Esc, ✕,
// Got it or a click on the dimmed backdrop closes it. Deletes itself.
QDialog *showCaptionsGuide(QWidget *from, QWidget *over = nullptr);
// "How broadcasts work", in the same modal: a broadcast's link is one page
// shared once, live each time you go live with it; without one, each
// stream has a new link.
QDialog *showBroadcastGuide(QWidget *from, QWidget *over = nullptr);

} // namespace ui
