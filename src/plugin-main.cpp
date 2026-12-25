/*
VocalStack for OBS
Copyright (C) 2026 VocalStack <support@vocalstack.com>

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>
#include <obs.hpp>

#include <QMainWindow>
#include <QMetaObject>
#include <QWidget>

#include "caption-overlay.hpp"
#include "dock.hpp"
#include "scene-sources.hpp"
#include "transcript-panel.hpp"
#include "translator.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

static Dock *dock = nullptr;
static CaptionOverlay *overlay = nullptr;
// Start/Stop, and one each for Start and Stop, for a key or a Stream Deck
// button that must never do the other. The first keeps the name and the
// save key it had as the only hotkey, so its bindings carry over.
static obs_hotkey_id toggle_hotkey = OBS_INVALID_HOTKEY_ID;
static obs_hotkey_id start_hotkey = OBS_INVALID_HOTKEY_ID;
static obs_hotkey_id stop_hotkey = OBS_INVALID_HOTKEY_ID;

static void on_toggle_hotkey(void *, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (pressed && dock)
		QMetaObject::invokeMethod(dock, []() { dock->toggle(); }, Qt::QueuedConnection);
}

static void on_start_hotkey(void *, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (pressed && dock)
		QMetaObject::invokeMethod(dock, []() { dock->startCaptions(); }, Qt::QueuedConnection);
}

static void on_stop_hotkey(void *, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (pressed && dock)
		QMetaObject::invokeMethod(dock, []() { dock->stopCaptions(); }, Qt::QueuedConnection);
}

// Tools → VocalStack: the dock, wherever it was left.
static void on_tools_menu(void *)
{
	if (dock)
		dock->bringToFront();
}

// The hotkeys' bindings ride in the scene collection, as OBS's own do.
static void on_save(obs_data_t *save_data, bool saving, void *)
{
	const struct {
		obs_hotkey_id id;
		const char *key;
	} hotkeys[] = {{toggle_hotkey, "vocalstack_toggle_hotkey"},
		       {start_hotkey, "vocalstack_start_hotkey"},
		       {stop_hotkey, "vocalstack_stop_hotkey"}};
	for (const auto &h : hotkeys) {
		if (saving) {
			OBSDataArrayAutoRelease keys = obs_hotkey_save(h.id);
			obs_data_set_array(save_data, h.key, keys);
		} else {
			OBSDataArrayAutoRelease keys = obs_data_get_array(save_data, h.key);
			obs_hotkey_load(h.id, keys);
		}
	}
}

static void on_frontend_event(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		overlay = CaptionOverlay::attach();
		if (dock) {
			dock->sceneCollectionLoaded();
			dock->setOverlay(overlay);
			auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
			dock->watchClose(main);
			dock->showFirstTime(main);
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
		if (dock)
			dock->sceneCollectionLoading();
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		if (dock)
			dock->sceneCollectionLoaded();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTING:
	case OBS_FRONTEND_EVENT_RECORDING_STARTING:
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING:
		// Before any frame goes out: no sample caption in it.
		if (dock)
			dock->obsGoingLive();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		if (dock)
			dock->obsOutputStarted();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		if (dock) {
			// Before the start it may cause: the subtitles' clock begins here.
			dock->recordingChanged(Dock::Recording::Started);
			dock->obsOutputStarted();
		}
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		if (dock)
			dock->obsOutputStopped();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
		if (dock) {
			dock->recordingChanged(Dock::Recording::Stopped);
			dock->obsOutputStopped();
		}
		break;
	case OBS_FRONTEND_EVENT_RECORDING_PAUSED:
		if (dock)
			dock->recordingChanged(Dock::Recording::Paused);
		break;
	case OBS_FRONTEND_EVENT_RECORDING_UNPAUSED:
		if (dock)
			dock->recordingChanged(Dock::Recording::Resumed);
		break;
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED:
	case OBS_FRONTEND_EVENT_VIRTUALCAM_STARTED:
		// The virtual camera has no STARTING: as early as OBS says.
		if (dock) {
			dock->obsGoingLive();
			dock->obsActivityChanged();
		}
		break;
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED:
	case OBS_FRONTEND_EVENT_VIRTUALCAM_STOPPED:
		if (dock)
			dock->obsActivityChanged();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		if (dock)
			dock->shutdown();
		delete overlay;
		overlay = nullptr;
		break;
	default:
		break;
	}
}

bool obs_module_load(void)
{
	// Before anything is built: the interface in OBS's language.
	install_translations(QString::fromUtf8(obs_get_locale()),
			     QString::fromUtf8(obs_get_module_data_path(obs_current_module())));
	if (!translations_locale().isEmpty())
		obs_log(LOG_INFO, "interface in %s", translations_locale().toUtf8().constData());
	// Before the dock, which hands the sources their captions.
	register_scene_sources();
	dock = new Dock();
	if (!obs_frontend_add_dock_by_id("vocalstack", obs_module_text("VocalStack"), dock)) {
		obs_log(LOG_ERROR, "could not add the VocalStack dock");
		delete dock;
		dock = nullptr;
	}
	// The live transcript in a dock of its own, to float and move to
	// another monitor.
	if (dock) {
		auto *panel = new TranscriptPanel();
		if (obs_frontend_add_dock_by_id("vocalstack-transcript", obs_module_text("VocalStack.Transcript"), panel))
			dock->setTranscriptPanel(panel);
		else {
			obs_log(LOG_ERROR, "could not add the VocalStack transcript dock");
			delete panel;
		}
	}
	// Under Tools too, where OBS's own caption tool is looked for.
	if (dock)
		obs_frontend_add_tools_menu_item(obs_module_text("VocalStack"), on_tools_menu, nullptr);
	obs_frontend_add_event_callback(on_frontend_event, nullptr);
	start_hotkey = obs_hotkey_register_frontend("vocalstack.start", obs_module_text("VocalStack.Start"),
						    on_start_hotkey, nullptr);
	stop_hotkey = obs_hotkey_register_frontend("vocalstack.stop", obs_module_text("VocalStack.Stop"),
						   on_stop_hotkey, nullptr);
	toggle_hotkey = obs_hotkey_register_frontend("vocalstack.toggle", obs_module_text("VocalStack.Toggle"),
						     on_toggle_hotkey, nullptr);
	obs_frontend_add_save_callback(on_save, nullptr);
	obs_log(LOG_INFO, "plugin loaded successfully (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(on_frontend_event, nullptr);
	obs_frontend_remove_save_callback(on_save, nullptr);
	obs_hotkey_unregister(toggle_hotkey);
	obs_hotkey_unregister(start_hotkey);
	obs_hotkey_unregister(stop_hotkey);
	remove_translations();
	obs_log(LOG_INFO, "plugin unloaded");
}
