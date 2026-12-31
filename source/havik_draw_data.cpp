#include "havik_draw_data.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace HavikRenderer {

static bool IsFinite(float value) {
    return std::isfinite(value);
}

bool VisitDrawData(const ImDrawData* drawData,
                   PacketVisitor visitor,
                   void* userData,
                   FrameInfo* frameInfo,
                   Stats* stats) {
    if (!drawData || drawData->CmdLists.Size < 0 ||
        drawData->TotalVtxCount < 0 || drawData->TotalIdxCount < 0)
        return false;

    const ImVec2 displayPos = drawData->DisplayPos;
    const ImVec2 displaySize = drawData->DisplaySize;
    const ImVec2 framebufferScale = drawData->FramebufferScale;

    if (!IsFinite(displayPos.x) || !IsFinite(displayPos.y) ||
        !IsFinite(displaySize.x) || !IsFinite(displaySize.y) ||
        !IsFinite(framebufferScale.x) || !IsFinite(framebufferScale.y) ||
        displaySize.x <= 0.0f || displaySize.y <= 0.0f ||
        framebufferScale.x <= 0.0f || framebufferScale.y <= 0.0f)
        return false;

    const float framebufferWidth = displaySize.x * framebufferScale.x;
    const float framebufferHeight = displaySize.y * framebufferScale.y;
    if (!IsFinite(framebufferWidth) || !IsFinite(framebufferHeight) ||
        framebufferWidth <= 0.0f || framebufferHeight <= 0.0f)
        return false;

    FrameInfo frame = {};
    frame.displayPosition = displayPos;
    frame.displaySize = displaySize;
    frame.framebufferScale = framebufferScale;
    frame.listCount = drawData->CmdLists.Size;
    frame.totalVertexCount = drawData->TotalVtxCount;
    frame.totalIndexCount = drawData->TotalIdxCount;

    Stats result = {};
    result.listCount = drawData->CmdLists.Size;
    result.totalVertexCount = drawData->TotalVtxCount;
    result.totalIndexCount = drawData->TotalIdxCount;

    if (frameInfo)
        *frameInfo = frame;

    int64_t observedVertices = 0;
    int64_t observedIndices = 0;

    for (int listIndex = 0; listIndex < drawData->CmdLists.Size; ++listIndex) {
        const ImDrawList* list = drawData->CmdLists[listIndex];
        if (!list)
            return false;

        const int vertexCount = list->VtxBuffer.Size;
        const int indexCount = list->IdxBuffer.Size;
        if (vertexCount < 0 || indexCount < 0)
            return false;

        observedVertices += vertexCount;
        observedIndices += indexCount;
        if (observedVertices > std::numeric_limits<int>::max() ||
            observedIndices > std::numeric_limits<int>::max())
            return false;

        for (int commandIndex = 0; commandIndex < list->CmdBuffer.Size; ++commandIndex) {
            const ImDrawCmd* command = &list->CmdBuffer[commandIndex];
            DrawPacket packet = {};
            packet.list = list;
            packet.command = command;
            packet.vertices = list->VtxBuffer.Data;
            packet.vertexCount = vertexCount;
            packet.indices = list->IdxBuffer.Data;
            packet.indexCount = indexCount;
            packet.elementCount = command->ElemCount;
            packet.indexOffset = command->IdxOffset;
            packet.vertexOffset = command->VtxOffset;
            packet.textureId = command->TexRef.GetTexID();
            packet.userCallback = command->UserCallback;
            packet.userCallbackData = command->UserCallbackData;

            if (command->UserCallback) {
                if (command->UserCallback == ImDrawCallback_ResetRenderState) {
                    packet.kind = PacketKind::ResetRenderState;
                    ++result.resetPacketCount;
                } else {
                    packet.kind = PacketKind::UserCallback;
                    ++result.userCallbackCount;
                }
            } else {
                if (command->IdxOffset > static_cast<unsigned int>(indexCount) ||
                    command->ElemCount > static_cast<unsigned int>(indexCount) - command->IdxOffset ||
                    command->VtxOffset > static_cast<unsigned int>(vertexCount) ||
                    (command->ElemCount > 0 &&
                     command->VtxOffset >= static_cast<unsigned int>(vertexCount)) ||
                    (command->ElemCount % 3u) != 0u)
                    return false;

                for (unsigned int i = 0; i < command->ElemCount; ++i) {
                    const unsigned int referencedIndex =
                        static_cast<unsigned int>(list->IdxBuffer[command->IdxOffset + i]);
                    if (referencedIndex >=
                        static_cast<unsigned int>(vertexCount) - command->VtxOffset)
                        return false;
                }

                const ImVec4 clip = command->ClipRect;
                if (!IsFinite(clip.x) || !IsFinite(clip.y) ||
                    !IsFinite(clip.z) || !IsFinite(clip.w) ||
                    clip.z < clip.x || clip.w < clip.y)
                    return false;

                const float left = (clip.x - displayPos.x) * framebufferScale.x;
                const float top = (clip.y - displayPos.y) * framebufferScale.y;
                const float right = (clip.z - displayPos.x) * framebufferScale.x;
                const float bottom = (clip.w - displayPos.y) * framebufferScale.y;
                if (!IsFinite(left) || !IsFinite(top) ||
                    !IsFinite(right) || !IsFinite(bottom))
                    return false;

                packet.kind = PacketKind::Draw;
                packet.framebufferClipRect = ImVec4(
                    std::max(0.0f, std::min(left, framebufferWidth)),
                    std::max(0.0f, std::min(top, framebufferHeight)),
                    std::max(0.0f, std::min(right, framebufferWidth)),
                    std::max(0.0f, std::min(bottom, framebufferHeight)));
                ++result.drawPacketCount;
            }

            ++result.packetCount;
            if (visitor && !visitor(packet, userData)) {
                if (stats)
                    *stats = result;
                return false;
            }
        }
    }

    if (observedVertices != drawData->TotalVtxCount ||
        observedIndices != drawData->TotalIdxCount)
        return false;

    if (stats)
        *stats = result;
    return true;
}

} // namespace HavikRenderer
