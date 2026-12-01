#define module app
#include "mod.h"
#if AUTOMOD_CONFIG_DISPATCH_BUILTIN && AUTOMOD_CONFIG_TYPEDEFS_C11
int app_mode = 1;
#else
int app_mode = 0;
#endif
