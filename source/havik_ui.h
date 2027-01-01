#pragma once

namespace HavikUI {
    // categoryDelta: -1 selects the previous category, +1 the next.
    void HandleController(int categoryDelta);
    void Back();

    // Builds one HAVIK Dear ImGui frame. A platform renderer must submit the
    // resulting ImDrawData before this can appear in-game.
    void Render();
}
