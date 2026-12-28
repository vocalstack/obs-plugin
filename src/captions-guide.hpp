#pragma once

#include <functional>

class QColor;
class QDialog;
class QPainter;
class QRectF;
class QWidget;

namespace ui {

// "How captions work": a modal over `over` (the OBS window; `from`'s window
// when null) that shows, in a drawn diagram and a table, where each kind
// of caption goes and who sees it. Styled after `from` (the dock). Esc, ✕,
// Got it or a click on the dimmed backdrop closes it. Deletes itself.
QDialog *showCaptionsGuide(QWidget *from, QWidget *over = nullptr);
// "How broadcasts work", in the same modal: a broadcast's link is one page
// shared once, live each time you go live with it; without one, each
// stream has a new link.
QDialog *showBroadcastGuide(QWidget *from, QWidget *over = nullptr);
// "Which language will people speak?", in the same modal: what One language
// and Auto detect each are, with an example. `automatic`: Auto detect is the
// choice now; `broadcast`: it is a broadcast's. Its two buttons keep the
// choice, or make the other one (`other`).
QDialog *showSpokenGuide(QWidget *from, QWidget *over, bool automatic, bool broadcast, const std::function<void()> &other);
// "See who said what": what Detect speakers' three choices look like.
QDialog *showSpeakersGuide(QWidget *from, QWidget *over = nullptr);

// The three kinds of caption, and the guide's picture of each: beside its
// row's name in the dock too. `box` is square.
enum class CaptionKind { OnVideo, ClosedCaptions, ViewerLink };
void drawCaptionIcon(QPainter &p, const QRectF &box, CaptionKind kind, const QColor &colour);

} // namespace ui
