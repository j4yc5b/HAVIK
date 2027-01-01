// VansOverlay-Plugin-Base - test menu. This is the only file you need to edit
// to build your own menu: change the rows in DrawMenu(), wire your own state.
#include "ov.h"
#include "ov_pad.h"
#include "../third_party/imgui/imgui.h"
#include <string.h>
#include <stdio.h>

extern "C" const unsigned char ov_font_noto[], ov_font_noto_end[];
__asm__(".section .rodata\n.balign 16\n.global ov_font_noto\n.hidden ov_font_noto\nov_font_noto:\n"
        ".incbin \"third_party/fonts/NotoSans-Regular.ttf\"\n"
        ".global ov_font_noto_end\n.hidden ov_font_noto_end\nov_font_noto_end:\n");

namespace {
bool  g_open = false;
float g_fps = 0.0f;
int   g_sel = 0;                 // selected row
uint32_t g_prevButtons = 0;

// ---- test state: replace with your own ----
bool  t_toggleA = false;
bool  t_toggleB = true;
float t_sliderF = 0.50f;
int   t_sliderI = 50;
int   t_selector = 0;
int   t_clicks = 0;
const char* kSelectorOpts[] = { "Option One", "Option Two", "Option Three" };
enum { ROW_TOGGLE_A, ROW_TOGGLE_B, ROW_SLIDER_F, ROW_SLIDER_I, ROW_SELECTOR, ROW_BUTTON, ROW_TOAST, ROW_COUNT };

void Activate(int row, int dir) {   // dir: -1 left, +1 right/cross
    switch (row) {
    case ROW_TOGGLE_A: t_toggleA = !t_toggleA; OvLog("[TEST] Toggle A = %d", (int)t_toggleA); break;
    case ROW_TOGGLE_B: t_toggleB = !t_toggleB; OvLog("[TEST] Toggle B = %d", (int)t_toggleB); break;
    case ROW_SLIDER_F: t_sliderF += 0.05f * dir; if (t_sliderF < 0) t_sliderF = 0; if (t_sliderF > 1) t_sliderF = 1; break;
    case ROW_SLIDER_I: t_sliderI += 5 * dir; if (t_sliderI < 0) t_sliderI = 0; if (t_sliderI > 100) t_sliderI = 100; break;
    case ROW_SELECTOR: t_selector = (t_selector + dir + 3) % 3; break;
    case ROW_BUTTON: if (dir > 0) { ++t_clicks; OvLog("[TEST] button clicked (%d)", t_clicks); } break;
    case ROW_TOAST: if (dir > 0) OvNotify("VansOverlay Base test toast"); break;
    }
}

void Row(int idx, const char* label, const char* value) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = 34.0f;
    if (idx == g_sel) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(70, 120, 220, 255), 6.0f);
    dl->AddText(ImVec2(p.x + 14, p.y + 6), IM_COL32(255, 255, 255, 255), label);
    const ImVec2 vs = ImGui::CalcTextSize(value);
    dl->AddText(ImVec2(p.x + w - vs.x - 14, p.y + 6), IM_COL32(255, 220, 120, 255), value);
    ImGui::Dummy(ImVec2(w, h));
}

void DrawMenu(uint32_t w, uint32_t h) {
    ImGui::SetNextWindowPos(ImVec2(w * 0.06f, h * 0.12f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Always);
    ImGui::Begin("VansOverlay-Plugin-Base", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::Text("VansOverlay-Plugin-Base");
    ImGui::TextDisabled("L3+R1 close - D-Pad navigate - Cross select - Left/Right adjust");
    ImGui::Separator();
    char v[64];
    Row(ROW_TOGGLE_A, "Test Toggle A", t_toggleA ? "ON" : "OFF");
    Row(ROW_TOGGLE_B, "Test Toggle B", t_toggleB ? "ON" : "OFF");
    snprintf(v, sizeof(v), "%.2f", t_sliderF); Row(ROW_SLIDER_F, "Test Slider (float)", v);
    snprintf(v, sizeof(v), "%d", t_sliderI);   Row(ROW_SLIDER_I, "Test Slider (int)", v);
    Row(ROW_SELECTOR, "Test Selector", kSelectorOpts[t_selector]);
    snprintf(v, sizeof(v), "clicked %d", t_clicks); Row(ROW_BUTTON, "Test Button", v);
    Row(ROW_TOAST, "Send Test Toast", ">");
    ImGui::Separator();
    ImGui::TextDisabled("FPS %.0f   GPU: %s", g_fps, OvGnm::Status() ? OvGnm::Status() : "ready");
    ImGui::End();
}
}  // namespace

namespace OvMenu {
void Init() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ImFontConfig cfg; cfg.FontDataOwnedByAtlas = false;
    io.Fonts->AddFontFromMemoryTTF((void*)ov_font_noto, (int)(ov_font_noto_end - ov_font_noto), 24.0f, &cfg);
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 10.0f; s.WindowPadding = ImVec2(16, 14);
    s.Colors[ImGuiCol_WindowBg] = ImVec4(0.05f, 0.06f, 0.09f, 0.92f);
    OvLog("[MENU] ImGui context ready");
}
bool IsOpen() { return g_open; }
void SetFps(float fps) { g_fps = fps; }
uint32_t OnPad(uint32_t buttons, uint8_t, uint8_t) {
    const uint32_t pressed = buttons & ~g_prevButtons;
    g_prevButtons = buttons;
    if ((buttons & OV_BTN_L3) && (pressed & OV_BTN_R1)) {
        g_open = !g_open;
        OvLog("[MENU] %s", g_open ? "opened" : "closed");
        return 0xFFFFFFFFu;
    }
    if (!g_open) return 0;
    if (pressed & OV_BTN_DOWN) g_sel = (g_sel + 1) % ROW_COUNT;
    if (pressed & OV_BTN_UP)   g_sel = (g_sel + ROW_COUNT - 1) % ROW_COUNT;
    if (pressed & OV_BTN_LEFT)  Activate(g_sel, -1);
    if (pressed & (OV_BTN_RIGHT | OV_BTN_CROSS)) Activate(g_sel, +1);
    if (pressed & OV_BTN_CIRCLE) g_open = false;
    return 0xFFFFFFFFu;   // game sees no pad while menu is open
}
ImDrawData* Frame(uint32_t w, uint32_t h) {
    if (!OvGnm::FontTexture()) return nullptr;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)w, (float)h);
    io.DeltaTime = 1.0f / 60.0f;
    io.Fonts->SetTexID((ImTextureID)(intptr_t)OvGnm::FontTexture());
    ImGui::NewFrame();
    if (g_open) DrawMenu(w, h);
    else {   // small hint so you know the overlay is alive
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        dl->AddRectFilled(ImVec2(24, 24), ImVec2(360, 64), IM_COL32(10, 12, 18, 190), 8.0f);
        dl->AddText(ImVec2(40, 34), IM_COL32(255, 255, 255, 255), "VansOverlay Base - L3 + R1");
    }
    ImGui::Render();
    return ImGui::GetDrawData();
}
}  // namespace OvMenu
