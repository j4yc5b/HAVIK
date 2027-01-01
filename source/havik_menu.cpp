// HAVIK menu adapter for the VansOverlay OpenGNM engine.
// Input hooks publish atomic snapshots; only the flip/render thread touches ImGui.
#include "ov.h"
#include "ov_pad.h"
#include "havik_ui.h"
#include "imgui.h"
#include <stdint.h>
#include <orbis/libkernel.h>

extern "C" const unsigned char ov_font_noto[], ov_font_noto_end[];
__asm__(".section .rodata\n.balign 16\n.global ov_font_noto\n.hidden ov_font_noto\nov_font_noto:\n"
        ".incbin \"third_party/fonts/NotoSans-Regular.ttf\"\n"
        ".global ov_font_noto_end\n.hidden ov_font_noto_end\nov_font_noto_end:\n");

namespace {
bool g_open = false;
uint32_t g_previousButtons = 0;
uint32_t g_held = 0;
uint32_t g_pressed = 0;
uint32_t g_suppressedChord = 0;
uint64_t g_circleStartedUs = 0;
bool g_backRequested = false;
bool g_suppressCircleUntilRelease = false;

constexpr uint32_t kOpenChord = OV_BTN_DOWN | OV_BTN_CROSS;
constexpr uint64_t kCloseHoldUs = 500000;

template <typename T>
T AtomicLoad(T* value) {
    return __atomic_load_n(value, __ATOMIC_ACQUIRE);
}
template <typename T>
void AtomicStore(T* target, T value) {
    __atomic_store_n(target, value, __ATOMIC_RELEASE);
}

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
    return AtomicLoad(&g_open);
}

void SetFps(float) {
    // Reserved for the HAVIK diagnostics panel.
}

uint32_t OnPad(uint32_t buttons, uint8_t, uint8_t) {
    const uint32_t previous =
        __atomic_exchange_n(&g_previousButtons, buttons, __ATOMIC_ACQ_REL);
    const uint32_t pressed = buttons & ~previous;
    const bool wasOpen = AtomicLoad(&g_open);

    if (!wasOpen) {
        if (AtomicLoad(&g_suppressCircleUntilRelease)) {
            if (buttons & OV_BTN_CIRCLE)
                return 0xFFFFFFFFu;
            AtomicStore(&g_suppressCircleUntilRelease, false);
        }
        if ((buttons & kOpenChord) == kOpenChord &&
            (previous & kOpenChord) != kOpenChord) {
            AtomicStore(&g_suppressedChord, buttons & kOpenChord);
            AtomicStore(&g_held, 0u);
            AtomicStore(&g_pressed, 0u);
            AtomicStore(&g_circleStartedUs, uint64_t(0));
            AtomicStore(&g_backRequested, false);
            AtomicStore(&g_open, true);
            OvLog("[HAVIK] menu opened");
            return 0xFFFFFFFFu;
        }
        return 0;
    }

    // Do not let the opening DOWN+CROSS chord leak into the first menu frame.
    uint32_t suppressed = AtomicLoad(&g_suppressedChord);
    suppressed &= buttons;
    AtomicStore(&g_suppressedChord, suppressed);
    const uint32_t menuButtons = buttons & ~suppressed;
    const uint32_t menuPressed = pressed & ~suppressed;
    AtomicStore(&g_held, menuButtons);
    __atomic_fetch_or(&g_pressed, menuPressed, __ATOMIC_RELEASE);

    const uint64_t now = sceKernelGetProcessTime();
    if (buttons & OV_BTN_CIRCLE) {
        const uint64_t started = AtomicLoad(&g_circleStartedUs);
        if (started == 0) {
            uint64_t empty = 0;
            __atomic_compare_exchange_n(
                &g_circleStartedUs, &empty, now, false,
                __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
        } else if (now - started >= kCloseHoldUs) {
            AtomicStore(&g_open, false);
            AtomicStore(&g_held, 0u);
            AtomicStore(&g_pressed, 0u);
            AtomicStore(&g_circleStartedUs, uint64_t(0));
            AtomicStore(&g_suppressedChord, 0u);
            AtomicStore(&g_suppressCircleUntilRelease, true);
            OvLog("[HAVIK] menu closed by Circle hold");
        }
    } else {
        const uint64_t started =
            __atomic_exchange_n(&g_circleStartedUs, uint64_t(0), __ATOMIC_ACQ_REL);
        if (started != 0 && now - started < kCloseHoldUs)
            AtomicStore(&g_backRequested, true);
    }

    return 0xFFFFFFFFu;
}

ImDrawData* Frame(uint32_t width, uint32_t height) {
    if (!AtomicLoad(&g_open) || width == 0 || height == 0)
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

    const uint32_t held = AtomicLoad(&g_held);
    const uint32_t pressed =
        __atomic_exchange_n(&g_pressed, 0u, __ATOMIC_ACQ_REL);
    if (__atomic_exchange_n(&g_backRequested, false, __ATOMIC_ACQ_REL))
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
