#include <cstdio>
#include "imgui.h"
#include "havik_ui.h"

int main() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = ImVec2(1920.0f, 1080.0f);
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    io.DeltaTime = 1.0f / 60.0f;

    if (!io.Fonts->Build()) {
        std::fprintf(stderr, "HAVIK UI smoke test failed: font atlas build failed\n");
        ImGui::DestroyContext();
        return 1;
    }

    unsigned char* pixels = nullptr;
    int width = 0;
    int height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

    ImGui::NewFrame();
    HavikUI::Render();
    ImGui::Render();

    const ImDrawData* drawData = ImGui::GetDrawData();
    const int lists = drawData ? drawData->CmdLists.Size : -1;
    const int vertices = drawData ? drawData->TotalVtxCount : -1;
    std::printf("HAVIK UI metrics: pixels=%s atlas=%dx%d lists=%d vertices=%d\n",
                pixels ? "yes" : "no", width, height, lists, vertices);

    if (!pixels || width <= 0 || height <= 0 ||
        !drawData || drawData->CmdLists.Size <= 0 || drawData->TotalVtxCount <= 0) {
        std::fprintf(stderr, "HAVIK UI smoke test failed: no usable draw data\n");
        ImGui::DestroyContext();
        return 1;
    }

    std::printf("HAVIK UI smoke test passed\n");
    ImGui::DestroyContext();
    return 0;
}
