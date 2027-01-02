// Solace plugin entry. Keeps the proven VansOverlay GNM renderer and hook path.
#include <orbis/libkernel.h>
#include <Common.h>
#include <stdint.h>
#include "ov.h"

#define attr_module_hidden __attribute__((weak)) __attribute__((visibility("hidden")))
#define attr_public __attribute__((visibility("default")))

attr_public const char* g_pluginName = "Solace";
attr_public const char* g_pluginDesc = "Solace in-game interface";
attr_public const char* g_pluginAuth = "Solace";
attr_public uint32_t g_pluginVersion = 0x101;

void* OvHookThread(void*);

extern "C" {
int32_t attr_module_hidden module_start(size_t, const void*) {
    klog("[Solace] module_start entered\n");
    OrbisPthread t;
    const int rc = scePthreadCreate(&t, NULL, OvHookThread, NULL, "solace_hook");
    if (rc != 0) {
        klog("[Solace] ERROR: hook thread creation failed (%d)\n", rc);
        return rc;
    }
    scePthreadDetach(t);
    klog("[Solace] hook thread created\n");
    return 0;
}
int32_t attr_module_hidden module_stop(int64_t, const void*) {
    klog("[Solace] stop\n");
    return 0;
}
}
extern "C" void __assert_fail(const char*, const char*, unsigned, const char*) {}
