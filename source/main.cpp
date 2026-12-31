// Stage 1: validates Dear ImGui initialization and draw-data generation.
// This does not install a graphics hook or present the menu on screen.
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <orbis/libkernel.h>
#include "imgui.h"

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
    Notify("Stage 1: creating ImGui context");

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = NULL;
    io.LogFilename = NULL;
    io.DisplaySize = ImVec2(1920.0f, 1080.0f);

    unsigned char* pixels = NULL;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);

    ImGui::NewFrame();
    ImGui::Begin("HAVIK - Stage 1");
    ImGui::TextUnformatted("ImGui context initialized");
    ImGui::Button("Renderer not connected");
    ImGui::End();
    ImGui::Render();

    char msg[128];
    snprintf(msg, sizeof(msg), "Stage 1 OK: atlas %dx%d, %d vertices",
             w, h, ImGui::GetDrawData()->TotalVtxCount);
    Notify(msg);
    return NULL;
}

extern "C" {
EXPORT const char* g_pluginName = "HAVIK";
EXPORT const char* g_pluginDesc = "Dear ImGui stage 1 validation";
EXPORT const char* g_pluginAuth = "j4yc5b";
EXPORT unsigned int g_pluginVersion = 0x00000100;

EXPORT int plugin_load(int, const char**) {
    OrbisPthread thread;
    if (scePthreadCreate(&thread, NULL, Worker, NULL, "havik_worker") == 0)
        scePthreadDetach(thread);
    return 0;
}
EXPORT int plugin_unload(int, const char**) { return 0; }
int module_start(size_t, const void*) { return 0; }
int module_stop(size_t, const void*) { return 0; }
}
