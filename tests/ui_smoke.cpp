#include <cstdio>
#include <limits>
#include "imgui.h"
#include "havik_ui.h"
#include "havik_draw_data.h"

struct VisitState {
    int draws;
    int callbacks;
    bool valid;
};

static bool InspectPacket(const HavikRenderer::DrawPacket& packet, void* userData) {
    VisitState* state = static_cast<VisitState*>(userData);
    if (packet.kind == HavikRenderer::PacketKind::Draw) {
        ++state->draws;
        if (!packet.list || !packet.command || !packet.vertices || !packet.indices ||
            packet.elementCount == 0 || (packet.elementCount % 3u) != 0u ||
            packet.indexOffset + packet.elementCount > static_cast<unsigned int>(packet.indexCount) ||
            packet.vertexOffset >= static_cast<unsigned int>(packet.vertexCount) ||
            packet.framebufferClipRect.x < 0.0f ||
            packet.framebufferClipRect.y < 0.0f ||
            packet.framebufferClipRect.z > 1920.0f ||
            packet.framebufferClipRect.w > 1080.0f ||
            packet.framebufferClipRect.z < packet.framebufferClipRect.x ||
            packet.framebufferClipRect.w < packet.framebufferClipRect.y)
            state->valid = false;
    } else {
        ++state->callbacks;
    }
    return true;
}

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

    ImDrawData* drawData = ImGui::GetDrawData();
    const int lists = drawData ? drawData->CmdLists.Size : -1;
    const int vertices = drawData ? drawData->TotalVtxCount : -1;

    VisitState visit = {};
    visit.valid = true;
    HavikRenderer::FrameInfo frame = {};
    HavikRenderer::Stats stats = {};
    const bool visited = HavikRenderer::VisitDrawData(
        drawData, InspectPacket, &visit, &frame, &stats);

    bool malformedRejected = false;
    if (drawData && drawData->CmdLists.Size > 0 &&
        drawData->CmdLists[0]->CmdBuffer.Size > 0) {
        ImDrawCmd* firstCommand = &drawData->CmdLists[0]->CmdBuffer[0];
        const unsigned int savedOffset = firstCommand->IdxOffset;
        firstCommand->IdxOffset = std::numeric_limits<unsigned int>::max();
        malformedRejected = !HavikRenderer::VisitDrawData(
            drawData, nullptr, nullptr, nullptr, nullptr);
        firstCommand->IdxOffset = savedOffset;
    }

    std::printf("HAVIK UI metrics: atlas=%dx%d lists=%d vertices=%d indices=%d packets=%d draws=%d\n",
                width, height, lists, vertices,
                drawData ? drawData->TotalIdxCount : -1,
                stats.packetCount, stats.drawPacketCount);

    if (!pixels || width <= 0 || height <= 0 ||
        !drawData || lists <= 0 || vertices <= 0 ||
        !visited || !visit.valid || visit.draws <= 0 || !malformedRejected ||
        frame.displaySize.x != 1920.0f || frame.displaySize.y != 1080.0f ||
        stats.totalIndexCount <= 0) {
        std::fprintf(stderr, "HAVIK UI smoke test failed: invalid or unusable draw packets\n");
        ImGui::DestroyContext();
        return 1;
    }

    std::printf("HAVIK UI draw-packet test passed; malformed packet rejected\n");
    ImGui::DestroyContext();
    return 0;
}
