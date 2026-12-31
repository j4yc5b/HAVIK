#include "havik_draw_data.h"

namespace HavikRenderer {

bool VisitDrawData(const ImDrawData* drawData,
                   PacketVisitor visitor,
                   void* userData,
                   FrameInfo* frameInfo,
                   Stats* stats) {
    if (!drawData || drawData->CmdLists.Size < 0 ||
        drawData->TotalVtxCount < 0 || drawData->TotalIdxCount < 0)
        return false;

    FrameInfo frame = {};
    frame.displayPosition = drawData->DisplayPos;
    frame.displaySize = drawData->DisplaySize;
    frame.framebufferScale = drawData->FramebufferScale;
    frame.listCount = drawData->CmdLists.Size;
    frame.totalVertexCount = drawData->TotalVtxCount;
    frame.totalIndexCount = drawData->TotalIdxCount;

    Stats result = {};
    result.listCount = drawData->CmdLists.Size;
    result.totalVertexCount = drawData->TotalVtxCount;
    result.totalIndexCount = drawData->TotalIdxCount;

    if (frameInfo)
        *frameInfo = frame;

    for (int listIndex = 0; listIndex < drawData->CmdLists.Size; ++listIndex) {
        const ImDrawList* list = drawData->CmdLists[listIndex];
        if (!list)
            return false;

        const int vertexCount = list->VtxBuffer.Size;
        const int indexCount = list->IdxBuffer.Size;
        if (vertexCount < 0 || indexCount < 0)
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
                    (command->ElemCount > 0 &&
                     command->VtxOffset >= static_cast<unsigned int>(vertexCount)) ||
                    command->VtxOffset > static_cast<unsigned int>(vertexCount))
                    return false;

                for (unsigned int i = 0; i < command->ElemCount; ++i) {
                    const unsigned int referencedIndex =
                        static_cast<unsigned int>(list->IdxBuffer[command->IdxOffset + i]);
                    if (referencedIndex > static_cast<unsigned int>(vertexCount) -
                                              command->VtxOffset - 1u)
                        return false;
                }

                packet.kind = PacketKind::Draw;
                packet.framebufferClipRect = ImVec4(
                    (command->ClipRect.x - drawData->DisplayPos.x) * drawData->FramebufferScale.x,
                    (command->ClipRect.y - drawData->DisplayPos.y) * drawData->FramebufferScale.y,
                    (command->ClipRect.z - drawData->DisplayPos.x) * drawData->FramebufferScale.x,
                    (command->ClipRect.w - drawData->DisplayPos.y) * drawData->FramebufferScale.y);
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

    if (stats)
        *stats = result;
    return true;
}

} // namespace HavikRenderer
