#pragma once

#include <cstddef>

// What the plugin and the Vulkan layer agree on to draw the HUD on Linux: the layer owns the ImGui context and calls
// the plugin inside its frame. Both are built from the same ImGui sources with the same defines. Plain C layout.
struct ImGuiContext;

struct HudLayerFrame {
    ImGuiContext* context;
    void* (*allocate)(size_t size, void* userData);
    void (*release)(void* pointer, void* userData);
    void* allocatorUserData;
    float width;
    float height;
};

// Called on the game's render thread: isFrameStarted 0 before ImGui::NewFrame (fonts), 1 after it (the panels).
typedef void (*HudLayerDrawFn)(const HudLayerFrame* frame, int isFrameStarted);

typedef void (*HudLayerSetDrawFn)(HudLayerDrawFn draw);
