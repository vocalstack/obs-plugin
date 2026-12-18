#include "overlay-mac.hpp"

#import <AppKit/AppKit.h>

#include <QWidget>

void overlay_join_main_window(QWidget *overlay, QWidget *mainWindow)
{
	if (!overlay || !mainWindow)
		return;
	NSView *overlayView = (__bridge NSView *)reinterpret_cast<void *>(overlay->winId());
	NSView *mainView = (__bridge NSView *)reinterpret_cast<void *>(mainWindow->window()->winId());
	NSWindow *overlayWindow = overlayView.window;
	NSWindow *main = mainView.window;
	if (!overlayWindow || !main || overlayWindow == main)
		return;
	// Allowed on a full-screen Space beside the window it belongs to.
	overlayWindow.collectionBehavior |= NSWindowCollectionBehaviorFullScreenAuxiliary;
	NSWindow *parent = overlayWindow.parentWindow;
	if (parent != main) {
		[parent removeChildWindow:overlayWindow];
		[main addChildWindow:overlayWindow ordered:NSWindowAbove];
	}
}
