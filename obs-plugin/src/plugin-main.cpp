#include <obs-module.h>
#include <obs-frontend-api.h>

#include <QWidget>

#include "info-dock.hpp"

void register_info_overlay_source();
#include "plugin-support.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "ja-JP")

namespace {
constexpr const char *kDockId = "kanachin-live-info-dock";
KanachinInfoDock *g_dock = nullptr;

void show_info_dock(void *)
{
	if (g_dock) {
		g_dock->show();
		g_dock->raise();
		g_dock->activateWindow();
	}
}

void on_frontend_event(enum obs_frontend_event event, void *)
{
	if (!g_dock)
		return;

	switch (event) {
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		g_dock->setStreamingState(true);
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		g_dock->setStreamingState(false);
		break;
	default:
		break;
	}
}
} // namespace

bool obs_module_load(void)
{
	obs_log(LOG_INFO, "Loading native OBS plugin version %s", PLUGIN_VERSION);

	register_info_overlay_source();

	auto *dock = new KanachinInfoDock();
	if (!obs_frontend_add_dock_by_id(kDockId, obs_module_text("DockTitle"), dock)) {
		delete dock;
		obs_log(LOG_ERROR, "Could not register the KANACHIN LIVE INFO dock");
		return false;
	}

	g_dock = dock;
	obs_frontend_add_tools_menu_item(obs_module_text("OpenDock"), show_info_dock, nullptr);
	obs_frontend_add_event_callback(on_frontend_event, nullptr);

	obs_log(LOG_INFO, "Native OBS dock registered");
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(on_frontend_event, nullptr);
	obs_frontend_remove_dock(kDockId);
	g_dock = nullptr;
	obs_log(LOG_INFO, "Native OBS plugin unloaded");
}
