#pragma once

namespace HavikUI {
    // Builds one HAVIK Dear ImGui frame. A platform renderer must submit the
    // resulting ImDrawData before this can appear in-game.
    void Render();
}
