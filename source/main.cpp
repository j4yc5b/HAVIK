// HAVIK plugin entry. Keeps the proven VansOverlay GNM renderer and hook path.
#include <orbis/libkernel.h>
#include <Common.h>
#include <stdint.h>
#include "ov.h"

#define attr_module_hidden __attribute__((weak)) __attribute__((visibility("hidden")))
#define attr_public __attribute__((visibility("default")))

attr_public const char* g_pluginName = "HAVIK";
attr_public const char* g_pluginDesc = "HAVIK in-game interface";
attr_public const char* g_pluginAuth = "HAVIK";
attr_public uint32_t g_pluginVersion = 0x101;

void* OvHookThread(void*);

extern "C" {
int32_t attr_module_hidden module_start(size_t, const void*) {
    klog("[HAVIK] module_start entered\n");
    OrbisPthread t;
    const int rc = scePthreadCreate(&t, NULL, OvHookThread, NULL, "havik_hook");
    if (rc != 0) {
        klog("[HAVIK] ERROR: hook thread creation failed (%d)\n", rc);
        return rc;
    }
    scePthreadDetach(t);
    klog("[HAVIK] hook thread created\n");
    return 0;
}
int32_t attr_module_hidden module_stop(int64_t, const void*) {
    klog("[HAVIK] stop\n");
    return 0;
}
}
extern "C" void __assert_fail(const char*, const char*, unsigned, const char*) {}
