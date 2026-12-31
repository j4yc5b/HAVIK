#pragma once

#include "imgui.h"

namespace HavikRenderer {

enum class PacketKind {
    Draw,
    ResetRenderState,
    UserCallback
};

struct DrawPacket {
    PacketKind kind;
    const ImDrawList* list;
    const ImDrawCmd* command;
    const ImDrawVert* vertices;
    int vertexCount;
    const ImDrawIdx* indices;
    int indexCount;
    unsigned int elementCount;
    unsigned int indexOffset;
    unsigned int vertexOffset;
    ImVec4 framebufferClipRect;
    ImTextureID textureId;
    ImDrawCallback userCallback;
    void* userCallbackData;
};

struct FrameInfo {
    ImVec2 displayPosition;
    ImVec2 displaySize;
    ImVec2 framebufferScale;
    int listCount;
    int totalVertexCount;
    int totalIndexCount;
};

struct Stats {
    int listCount;
    int packetCount;
    int drawPacketCount;
    int resetPacketCount;
    int userCallbackCount;
    int totalVertexCount;
    int totalIndexCount;
};

typedef bool (*PacketVisitor)(const DrawPacket& packet, void* userData);

// Converts ImGui's per-list draw data into validated, backend-neutral packets.
// The visitor owns neither the ImGui buffers nor the packet's referenced data.
// Returning false from the visitor stops iteration and makes this function fail.
bool VisitDrawData(const ImDrawData* drawData,
                   PacketVisitor visitor,
                   void* userData,
                   FrameInfo* frameInfo,
                   Stats* stats);

} // namespace HavikRenderer
