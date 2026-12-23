// Linux: draws the HUD inside the Vulkan layer's ImGui frame (hud_layer.h). Windows draws from overlay_windows.cpp.
#include "hud_overlay_linux.h"

#include "buttons_overlay.h"
#include "hud_fonts.h"
#include "imgui.h"
#include "overlay.h"
#include "plugin.h"

static ImGuiContext* fontContext = nullptr;

void HudLayerDraw(const HudLayerFrame* frame, int isFrameStarted) {
    ImGui::SetAllocatorFunctions(frame->allocate, frame->release, frame->allocatorUserData);
    ImGui::SetCurrentContext(frame->context);
    if (isFrameStarted == 0) {
        OverlaySetFrameSize(frame->width, frame->height);
        if (fontContext != frame->context) {
            fontContext = frame->context;
            HudLoadFonts(gameDirectory.c_str());
        }
        return;
    }
    ButtonsOverlayDrawFrame(frame->width, frame->height);
}
