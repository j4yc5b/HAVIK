// Stage 3: initializes the Dear ImGui UI core and polls the PS4 controller.
// A PS4 graphics/presentation backend is still required for on-screen output.
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <orbis/libkernel.h>
#include "imgui.h"
#include "havik_ui.h"
#include "havik_input.h"

#define EXPORT __attribute__((visibility("default")))

static void Notify(const char* text) {
    OrbisNotificationRequest n;
    memset(&n, 0, sizeof(n));
    n.targetId = -1;
    snprintf(n.message, sizeof(n.message), "%s", text);
    sceKernelSendNotificationRequest(0, &n, sizeof(n), 0);
}

static void* Worker(void*) {
    sceKernelUsleep(30 * 1000 * 1000);
    Notify("HAVIK: initializing Dear ImGui UI core");

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = NULL;
    io.LogFilename = NULL;
    io.DisplaySize = ImVec2(1920.0f, 1080.0f);
    io.DeltaTime = 1.0f / 60.0f;

    unsigned char* pixels = NULL;
    int width = 0;
    int height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

    ImGui::NewFrame();
    HavikUI::Render();
    ImGui::Render();

    ImDrawData* drawData = ImGui::GetDrawData();
    char message[160];
    snprintf(message, sizeof(message),
             "HAVIK UI core OK: %d lists, %d vertices, atlas %dx%d",
             drawData ? drawData->CmdLists.Size : 0,
             drawData ? drawData->TotalVtxCount : 0,
             width, height);
    Notify(message);
    return NULL;
}

extern "C" {
EXPORT const char* g_pluginName = "HAVIK";
EXPORT const char* g_pluginDesc = "Dear ImGui PS4 menu UI core";
EXPORT const char* g_pluginAuth = "j4yc5b";
EXPORT unsigned int g_pluginVersion = 0x00000300;

EXPORT int plugin_load(int, const char**) {
    if (HavikInput::Start())
        Notify("HAVIK INPUT: polling thread started");
    else
        Notify("HAVIK INPUT: failed to start polling thread");

    OrbisPthread thread;
    if (scePthreadCreate(&thread, NULL, Worker, NULL, "havik_worker") == 0)
        scePthreadDetach(thread);
    return 0;
}
EXPORT int plugin_unload(int, const char**) { return 0; }
int module_start(size_t, const void*) { return 0; }
int module_stop(size_t, const void*) { return 0; }
}
