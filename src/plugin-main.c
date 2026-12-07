#include <obs-module.h>
#include "rsmb-filter.h"

/* All libobs/graphics APIs used by this plugin are stable since OBS 28/29.
 * Report 29.0.0 so the binary loads on OBS 29, 30, 31, and 32+ (libobs
 * rejects plugins whose reported major/minor version exceeds the host). */
#undef LIBOBS_API_VER
#define LIBOBS_API_VER MAKE_SEMANTIC_VERSION(29, 0, 0)

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("rsmb-obs", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Real-time RSMB-style optical flow motion blur video filter";
}

bool obs_module_load(void)
{
	obs_register_source(&rsmb_filter_info);
	blog(LOG_INFO, "[rsmb-obs] Plugin loaded successfully (version 1.0.1)");
	return true;
}

void obs_module_unload(void)
{
	blog(LOG_INFO, "[rsmb-obs] Plugin unloaded");
}
