// VansOverlay-Plugin-Base - GoldHEN plugin entry. Draws an ImGui menu over
// the game, nothing else. Open/close with L3 + R1.
#include <orbis/libkernel.h>
#include <Common.h>
#include <stdint.h>
#include <string.h>
#include "ov.h"

#define attr_module_hidden __attribute__((weak)) __attribute__((visibility("hidden")))
#define attr_public __attribute__((visibility("default")))

attr_public const char* g_pluginName = "VansOverlay-Plugin-Base";
attr_public const char* g_pluginDesc = "ImGui overlay menu base (test buttons only)";
attr_public const char* g_pluginAuth = "Vans";
attr_public uint32_t g_pluginVersion = 0x100;  // 1.0

void* OvHookThread(void*);  // ov_hooks.cpp

extern "C" {
int32_t attr_module_hidden module_start(size_t, const void*) {
    klog("[VansOverlay-Plugin-Base] start\n");
    OrbisPthread t;
    if (scePthreadCreate(&t, NULL, OvHookThread, NULL, "ov_hook") == 0) scePthreadDetach(t);
    return 0;
}
int32_t attr_module_hidden module_stop(int64_t, const void*) {
    klog("[VansOverlay-Plugin-Base] stop\n");
    return 0;
}
}
extern "C" void __assert_fail(const char*, const char*, unsigned, const char*) {}
