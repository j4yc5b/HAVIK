#include "havik_input.h"

#include <atomic>
#include <stdio.h>
#include <string.h>
#include <orbis/libkernel.h>
#include <orbis/Pad.h>

namespace {
    std::atomic<bool> g_running(false);
    std::atomic<bool> g_menuOpen(false);
    int g_padHandle = -1;

    void NotifyInput(const char* message) {
        OrbisNotificationRequest request;
        memset(&request, 0, sizeof(request));
        request.targetId = -1;
        snprintf(request.message, sizeof(request.message), "%s", message);
        sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
    }

    void* PollController(void*) {
        // The game may already have initialized libScePad. A failed init is
        // not fatal; opening a controller handle below is the real test.
        scePadInit();

        while (g_running.load()) {
            if (g_padHandle < 0) {
                g_padHandle = scePadOpen(0, ORBIS_PAD_PORT_TYPE_STANDARD, 0, NULL);
                if (g_padHandle < 0) {
                    sceKernelUsleep(1000 * 1000);
                    continue;
                }
                NotifyInput("HAVIK INPUT: controller connected; Down + X toggles menu state");
            }

            OrbisPadData state;
            memset(&state, 0, sizeof(state));
            const int result = scePadReadState(g_padHandle, &state);
            if (result != 0) {
                scePadClose(g_padHandle);
                g_padHandle = -1;
                NotifyInput("HAVIK INPUT: controller read failed; retrying");
                sceKernelUsleep(250 * 1000);
                continue;
            }

            const unsigned int combo =
                ORBIS_PAD_BUTTON_DOWN | ORBIS_PAD_BUTTON_CROSS;
            const bool comboDown = (state.buttons & combo) == combo;
            static bool previousComboDown = false;

            // Edge-triggered: holding the combo does not repeatedly toggle.
            if (comboDown && !previousComboDown) {
                const bool next = !g_menuOpen.load();
                g_menuOpen.store(next);
                NotifyInput(next
                    ? "HAVIK INPUT: Down + X detected; menu state OPEN"
                    : "HAVIK INPUT: Down + X detected; menu state CLOSED");
            }
            previousComboDown = comboDown;

            // Circle closes the menu when it is open.
            if (g_menuOpen.load() &&
                (state.buttons & ORBIS_PAD_BUTTON_CIRCLE)) {
                g_menuOpen.store(false);
                NotifyInput("HAVIK INPUT: Circle detected; menu state CLOSED");
                while (g_running.load()) {
                    OrbisPadData releaseState;
                    memset(&releaseState, 0, sizeof(releaseState));
                    if (scePadReadState(g_padHandle, &releaseState) != 0 ||
                        !(releaseState.buttons & ORBIS_PAD_BUTTON_CIRCLE))
                        break;
                    sceKernelUsleep(8000);
                }
            }

            sceKernelUsleep(8000);
        }

        if (g_padHandle >= 0) {
            scePadClose(g_padHandle);
            g_padHandle = -1;
        }
        return NULL;
    }
}

bool HavikInput::Start() {
    bool expected = false;
    if (!g_running.compare_exchange_strong(expected, true))
        return true;

    OrbisPthread thread;
    const int result = scePthreadCreate(
        &thread, NULL, PollController, NULL, "havik_input");
    if (result != 0) {
        g_running.store(false);
        return false;
    }
    scePthreadDetach(thread);
    return true;
}

bool HavikInput::IsMenuOpen() {
    return g_menuOpen.load();
}
