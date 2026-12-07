#include <obs-module.h>
#include "rsmb-filter.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("rsmb-obs", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Real-time RSMB-style optical flow motion blur video filter";
}

bool obs_module_load(void)
{
	obs_register_source(&rsmb_filter_info);
	blog(LOG_INFO, "[rsmb-obs] Plugin loaded successfully (version 1.0.0)");
	return true;
}

void obs_module_unload(void)
{
	blog(LOG_INFO, "[rsmb-obs] Plugin unloaded");
}
