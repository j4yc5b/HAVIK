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
    io.DeltaTime = 1.0f / 60.0f;

    unsigned char* pixels = nullptr;
    int width = 0;
    int height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

    ImGui::NewFrame();
    HavikUI::Render();
    ImGui::Render();

    const ImDrawData* drawData = ImGui::GetDrawData();
    if (!pixels || width <= 0 || height <= 0 ||
        !drawData || drawData->CmdListsCount <= 0 || drawData->TotalVtxCount <= 0) {
        std::fprintf(stderr, "HAVIK UI smoke test failed: no usable draw data\n");
        ImGui::DestroyContext();
        return 1;
    }

    std::printf("HAVIK UI smoke test passed: %d command lists, %d vertices, atlas %dx%d\n",
                drawData->CmdListsCount, drawData->TotalVtxCount, width, height);
    ImGui::DestroyContext();
    return 0;
}
