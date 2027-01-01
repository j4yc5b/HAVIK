#include "havik_ui.h"
#include "imgui.h"

namespace {
    int g_selectedTab = 0;

    const char* kTabs[] = {
        "Home", "Player", "Vehicle", "World", "Recovery",
        "Teleport", "Misc", "Settings", "Testing"
    };

    const ImVec4 kAccent(0.66f, 0.48f, 0.96f, 1.0f);
    const ImVec4 kMuted(0.57f, 0.59f, 0.65f, 1.0f);

    void Panel(const char* id, const char* title, const char* detail) {
        ImGui::BeginChild(id, ImVec2(0.0f, 118.0f), ImGuiChildFlags_Borders);
        ImGui::Dummy(ImVec2(0.0f, 3.0f));
        ImGui::Indent(12.0f);
        ImGui::TextColored(kAccent, "%s", title);
        ImGui::Separator();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kMuted, "%s", detail);
        ImGui::PopTextWrapPos();
        ImGui::Unindent(12.0f);
        ImGui::EndChild();
    }

    void ApplyTheme() {
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowRounding = 7.0f;
        style.ChildRounding = 5.0f;
        style.FrameRounding = 4.0f;
        style.PopupRounding = 5.0f;
        style.ScrollbarRounding = 5.0f;
        style.WindowBorderSize = 1.0f;
        style.ChildBorderSize = 1.0f;
        style.FrameBorderSize = 0.0f;
        style.ItemSpacing = ImVec2(8.0f, 7.0f);
        style.FramePadding = ImVec2(9.0f, 6.0f);
        style.WindowPadding = ImVec2(12.0f, 12.0f);

        ImVec4* c = style.Colors;
        c[ImGuiCol_WindowBg]       = ImVec4(0.035f, 0.038f, 0.050f, 0.96f);
        c[ImGuiCol_ChildBg]        = ImVec4(0.055f, 0.058f, 0.075f, 0.94f);
        c[ImGuiCol_Border]         = ImVec4(0.20f, 0.19f, 0.27f, 0.85f);
        c[ImGuiCol_FrameBg]        = ImVec4(0.10f, 0.10f, 0.14f, 1.00f);
        c[ImGuiCol_FrameBgHovered] = ImVec4(0.17f, 0.14f, 0.23f, 1.00f);
        c[ImGuiCol_FrameBgActive]  = ImVec4(0.22f, 0.17f, 0.31f, 1.00f);
        c[ImGuiCol_Button]         = ImVec4(0.10f, 0.10f, 0.14f, 1.00f);
        c[ImGuiCol_ButtonHovered]  = ImVec4(0.23f, 0.18f, 0.34f, 1.00f);
        c[ImGuiCol_ButtonActive]   = ImVec4(0.30f, 0.22f, 0.44f, 1.00f);
        c[ImGuiCol_Header]         = ImVec4(0.17f, 0.13f, 0.25f, 1.00f);
        c[ImGuiCol_HeaderHovered]  = ImVec4(0.23f, 0.18f, 0.34f, 1.00f);
        c[ImGuiCol_HeaderActive]   = ImVec4(0.30f, 0.22f, 0.44f, 1.00f);
        c[ImGuiCol_CheckMark]      = kAccent;
        c[ImGuiCol_SliderGrab]     = kAccent;
        c[ImGuiCol_SliderGrabActive] = ImVec4(0.79f, 0.66f, 1.00f, 1.00f);
    }

    void DrawHome() {
        ImGui::TextColored(kAccent, "OVERVIEW");
        ImGui::TextColored(kMuted, "HAVIK controller and ImGui UI-core validation.");
        ImGui::Spacing();

        const float gap = ImGui::GetStyle().ItemSpacing.x;
        const float width = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
        ImGui::BeginChild("home_left", ImVec2(width, 0.0f), ImGuiChildFlags_None);
        Panel("home_runtime", "RUNTIME", "Dear ImGui context and the HAVIK UI frame are initialized. Controller polling is connected to the menu state.");
        Panel("home_graphics", "GRAPHICS", "The VansOverlay OpenGNM backend supplies the in-game draw path while HAVIK keeps its own interface.");
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("home_right", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
        Panel("home_input", "CONTROLLER", "DOWN + CROSS opens. Tap CIRCLE for Back; hold CIRCLE to close. D-pad navigates, CROSS selects, TRIANGLE tabs, and L1/R1 change categories.");
        Panel("home_modules", "MODULES", "Feature panels remain presentation scaffolding. No gameplay actions are wired.");
        ImGui::EndChild();
    }

    void DrawCategory(int tab) {
        ImGui::TextColored(kAccent, "%s", kTabs[tab]);
        ImGui::TextColored(kMuted, "HAVIK module layout");
        ImGui::Separator();

        const float gap = ImGui::GetStyle().ItemSpacing.x;
        const float width = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
        ImGui::BeginChild("category_left", ImVec2(width, 0.0f), ImGuiChildFlags_None);
        Panel("category_status", "MODULE STATUS", "The menu structure is ready for this category. Game-specific feature bindings have not been added.");
        Panel("category_controls", "CONTROLS", "D-pad navigation and Cross/Circle selection events are supplied by the PS4 controller adapter.");
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("category_right", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
        Panel("category_backend", "BACKEND", "The VansOverlay GNM backend submits HAVIK draw data into the game frame.");
        Panel("category_notes", "INTEGRATION NOTES", "Keep this category modular so verified UI and platform features can be added independently.");
        ImGui::EndChild();
    }

    void DrawTesting() {
        ImGui::TextColored(kAccent, "DIAGNOSTICS");
        ImGui::Separator();
        ImGuiIO& io = ImGui::GetIO();
        ImGui::Text("Display: %.0f x %.0f", io.DisplaySize.x, io.DisplaySize.y);
        ImGui::Text("Delta time: %.4f ms", io.DeltaTime * 1000.0f);
        ImGui::Text("Frame rate: %.1f FPS", io.Framerate);
        ImGui::Text("Backend renderer: %s",
                    io.BackendRendererName ? io.BackendRendererName : "NOT CONNECTED");
        ImGui::Text("Game input adapter: CONNECTED");
        ImGui::Text("Navigation: D-pad / Cross / Circle / L1 / R1");
    }
}

void HavikUI::HandleController(int categoryDelta) {
    if (categoryDelta < 0)
        g_selectedTab = (g_selectedTab + IM_ARRAYSIZE(kTabs) - 1) % IM_ARRAYSIZE(kTabs);
    else if (categoryDelta > 0)
        g_selectedTab = (g_selectedTab + 1) % IM_ARRAYSIZE(kTabs);
}

void HavikUI::Back() {
    g_selectedTab = 0;
}

void HavikUI::Render() {
    ApplyTheme();

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 size(595.0f, 550.0f);
    ImGui::SetNextWindowPos(
        ImVec2(viewport->WorkPos.x + (viewport->WorkSize.x - size.x) * 0.5f,
               viewport->WorkPos.y + (viewport->WorkSize.y - size.y) * 0.5f),
        ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings;

    if (!ImGui::Begin("HAVIK##root", nullptr, flags)) {
        ImGui::End();
        return;
    }

    ImGui::BeginChild("navigation", ImVec2(106.0f, 0.0f), ImGuiChildFlags_Borders);
    ImGui::Dummy(ImVec2(0.0f, 7.0f));
    ImGui::TextColored(kAccent, "HAVIK");
    ImGui::TextColored(kMuted, "PS4 / GTA V");
    ImGui::Separator();
    for (int i = 0; i < IM_ARRAYSIZE(kTabs); ++i) {
        if (ImGui::Selectable(kTabs[i], g_selectedTab == i, 0, ImVec2(0.0f, 35.0f)))
            g_selectedTab = i;
    }
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("workspace", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    ImGui::BeginChild("topbar", ImVec2(0.0f, 44.0f), ImGuiChildFlags_Borders);
    ImGui::TextColored(kAccent, "HAVIK");
    ImGui::SameLine();
    ImGui::TextColored(kMuted, "/  %s", kTabs[g_selectedTab]);
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 110.0f);
    ImGui::TextColored(kMuted, "UI CORE 0.3");
    ImGui::EndChild();

    ImGui::Spacing();
    ImGui::BeginChild("content", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    if (g_selectedTab == 0)
        DrawHome();
    else if (g_selectedTab == 8)
        DrawTesting();
    else
        DrawCategory(g_selectedTab);
    ImGui::EndChild();

    ImGui::EndChild();
    ImGui::End();
}
