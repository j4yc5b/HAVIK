// HAVIK menu adapter for the VansOverlay OpenGNM engine.
// Input hooks publish atomic snapshots; only the flip/render thread touches ImGui.
#include "ov.h"
#include "ov_pad.h"
#include "havik_ui.h"
#include "imgui.h"
#include <time.h> // Declare POSIX nanosleep before libc++ threading headers.
#include <atomic>
#include <stdint.h>
#include <orbis/libkernel.h>

extern "C" const unsigned char ov_font_noto[], ov_font_noto_end[];
__asm__(".section .rodata\n.balign 16\n.global ov_font_noto\n.hidden ov_font_noto\nov_font_noto:\n"
        ".incbin \"third_party/fonts/NotoSans-Regular.ttf\"\n"
        ".global ov_font_noto_end\n.hidden ov_font_noto_end\nov_font_noto_end:\n");

namespace {
std::atomic<bool> g_open{false};
std::atomic<uint32_t> g_previousButtons{0};
std::atomic<uint32_t> g_held{0};
std::atomic<uint32_t> g_pressed{0};
std::atomic<uint32_t> g_suppressedChord{0};
std::atomic<uint64_t> g_circleStartedUs{0};
std::atomic<bool> g_backRequested{false};
std::atomic<bool> g_suppressCircleUntilRelease{false};

constexpr uint32_t kOpenChord = OV_BTN_DOWN | OV_BTN_CROSS;
constexpr uint64_t kCloseHoldUs = 500000;

void ApplyKey(ImGuiIO& io, ImGuiKey key, uint32_t held, uint32_t pressed,
              uint32_t button) {
    const bool down = ((held | pressed) & button) != 0;
    io.AddKeyEvent(key, down);
}
}

namespace OvMenu {
void Init() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    io.Fonts->AddFontFromMemoryTTF(
        (void*)ov_font_noto,
        (int)(ov_font_noto_end - ov_font_noto),
        21.0f, &cfg);

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0f;
    style.WindowPadding = ImVec2(10.0f, 10.0f);
    OvLog("[HAVIK] ImGui context ready on VansOverlay backend");
}

bool IsOpen() {
    return g_open.load(std::memory_order_acquire);
}

void SetFps(float) {
    // Reserved for the HAVIK diagnostics panel.
}

uint32_t OnPad(uint32_t buttons, uint8_t, uint8_t) {
    const uint32_t previous =
        g_previousButtons.exchange(buttons, std::memory_order_acq_rel);
    const uint32_t pressed = buttons & ~previous;
    const bool wasOpen = g_open.load(std::memory_order_acquire);

    if (!wasOpen) {
        if (g_suppressCircleUntilRelease.load(std::memory_order_acquire)) {
            if (buttons & OV_BTN_CIRCLE)
                return 0xFFFFFFFFu;
            g_suppressCircleUntilRelease.store(false, std::memory_order_release);
        }
        if ((buttons & kOpenChord) == kOpenChord &&
            (previous & kOpenChord) != kOpenChord) {
            g_suppressedChord.store(buttons & kOpenChord,
                                    std::memory_order_release);
            g_held.store(0, std::memory_order_release);
            g_pressed.store(0, std::memory_order_release);
            g_circleStartedUs.store(0, std::memory_order_release);
            g_backRequested.store(false, std::memory_order_release);
            g_open.store(true, std::memory_order_release);
            OvLog("[HAVIK] menu opened");
            return 0xFFFFFFFFu;
        }
        return 0;
    }

    uint32_t suppressed = g_suppressedChord.load(std::memory_order_relaxed);
    suppressed &= buttons;
    g_suppressedChord.store(suppressed, std::memory_order_release);
    const uint32_t menuButtons = buttons & ~suppressed;
    const uint32_t menuPressed = pressed & ~suppressed;
    g_held.store(menuButtons, std::memory_order_release);
    g_pressed.fetch_or(menuPressed, std::memory_order_release);

    const uint64_t now = sceKernelGetProcessTime();
    if (buttons & OV_BTN_CIRCLE) {
        uint64_t started = g_circleStartedUs.load(std::memory_order_relaxed);
        if (started == 0) {
            uint64_t empty = 0;
            g_circleStartedUs.compare_exchange_strong(
                empty, now, std::memory_order_acq_rel);
        } else if (now - started >= kCloseHoldUs) {
            g_open.store(false, std::memory_order_release);
            g_held.store(0, std::memory_order_release);
            g_pressed.store(0, std::memory_order_release);
            g_circleStartedUs.store(0, std::memory_order_release);
            g_suppressedChord.store(0, std::memory_order_release);
            g_suppressCircleUntilRelease.store(true, std::memory_order_release);
            OvLog("[HAVIK] menu closed by Circle hold");
        }
    } else {
        const uint64_t started =
            g_circleStartedUs.exchange(0, std::memory_order_acq_rel);
        if (started != 0 && now - started < kCloseHoldUs)
            g_backRequested.store(true, std::memory_order_release);
    }

    return 0xFFFFFFFFu;
}

ImDrawData* Frame(uint32_t width, uint32_t height) {
    if (!g_open.load(std::memory_order_acquire) || width == 0 || height == 0)
        return nullptr;

    void* fontTexture = OvGnm::FontTexture();
    if (!fontTexture)
        return nullptr;

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)width, (float)height);
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.Fonts->SetTexID((ImTextureID)(intptr_t)fontTexture);
    io.BackendRendererName = "HAVIK / VansOverlay OpenGNM";

    const uint32_t held = g_held.load(std::memory_order_acquire);
    const uint32_t pressed = g_pressed.exchange(0, std::memory_order_acq_rel);
    if (g_backRequested.exchange(false, std::memory_order_acq_rel))
        HavikUI::Back();

    ApplyKey(io, ImGuiKey_UpArrow, held, pressed, OV_BTN_UP);
    ApplyKey(io, ImGuiKey_DownArrow, held, pressed, OV_BTN_DOWN);
    ApplyKey(io, ImGuiKey_LeftArrow, held, pressed, OV_BTN_LEFT);
    ApplyKey(io, ImGuiKey_RightArrow, held, pressed, OV_BTN_RIGHT);
    ApplyKey(io, ImGuiKey_Enter, held, pressed, OV_BTN_CROSS);
    ApplyKey(io, ImGuiKey_Tab, held, pressed, OV_BTN_TRIANGLE);

    if (pressed & OV_BTN_L1)
        HavikUI::HandleController(-1);
    else if (pressed & OV_BTN_R1)
        HavikUI::HandleController(1);

    // Square is reserved for the PS4 on-screen keyboard adapter; no fake
    // keyboard API call is made until the platform IME integration is added.
    ImGui::NewFrame();
    HavikUI::Render();
    ImGui::Render();
    return ImGui::GetDrawData();
}
} // namespace OvMenu
