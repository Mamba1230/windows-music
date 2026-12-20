#include <obs-module.h>
#include <plugin-support.h>

#include "core.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

OBS_MODULE_AUTHOR("MusicHub")

const char *obs_module_description(void)
{
	return "Now-playing overlay driven by Windows media sessions (GSMTC)";
}

bool obs_module_load(void)
{
	if (!wm::core_start())
		obs_log(LOG_WARNING, "core failed to start, overlay will be unavailable");
	wm::register_music_source();
	obs_log(LOG_INFO, "plugin loaded (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	wm::core_stop();
	obs_log(LOG_INFO, "plugin unloaded");
}
