#pragma once

class QWidget;

// macOS: makes `overlay` a child window of `mainWindow`'s, so it goes where
// OBS's window goes, into a full-screen Space too (a separate window stays on
// the desktop Space, behind it). Call once both are shown; again is harmless.
void overlay_join_main_window(QWidget *overlay, QWidget *mainWindow);
