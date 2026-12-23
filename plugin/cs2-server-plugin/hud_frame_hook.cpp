#include "hud_frame_hook.h"

#include <atomic>

#include "cdll_interfaces.h"
#include "hud_contract.h"
#include "hud_events.h"
#include "hud_frame_stage.h"
#include "log.h"
#ifndef _WIN32
#include "overlay.h"
#endif
#include "vtable.h"

typedef void (*FrameStageNotifyFn)(void* thisptr, ClientFrameStage_t curStage);
extern FrameStageNotifyFn originalFrameStageNotify;
void NewFrameStageNotify(void* thisptr, ClientFrameStage_t stage);

static void** hookedVtable = NULL;
static int hookedIndex = -1;
static std::atomic<bool> isDisabled{false};
static bool hasLoggedFirstFrame = false;

static void DisableFrameHook(int stage) {
    if (isDisabled.exchange(true)) {
        return;
    }

    Log("FrameStageNotify received stage %d, outside %d..%d: vtable slot %d is not FrameStageNotify. Unhooking, the "
        "%s.",
        stage, kMinFrameStage, kMaxFrameStage, hookedIndex, kHudLogInactive);
    if (!PatchVTableEntry(hookedVtable, hookedIndex, (void*)originalFrameStageNotify)) {
        Log("Restoring the original FrameStageNotify failed");
    }
}

static void HudFrameStageNotify(void* thisptr, ClientFrameStage_t stage) {
    if (isDisabled) {
        originalFrameStageNotify(thisptr, stage);
        return;
    }

    if (!IsPlausibleFrameStage((int)stage)) {
        DisableFrameHook((int)stage);
        originalFrameStageNotify(thisptr, stage);
        return;
    }

    if (stage == ClientFrameStage_t::FRAME_START && !hasLoggedFirstFrame) {
        hasLoggedFirstFrame = true;
        Log("%s", kHudLogFirstFrame);
    }

    NewFrameStageNotify(thisptr, stage);

    if (stage == ClientFrameStage_t::FRAME_START) {
#ifndef _WIN32
        OverlayPollCursor();
#endif
        HudOnFrameStart();
    } else if (stage == ClientFrameStage_t::FRAME_NET_UPDATE_POSTDATAUPDATE_END) {
        HudOnNetworkUpdate();
    } else if (stage == ClientFrameStage_t::FRAME_RENDER_START) {
        HudOnRenderStart();
    }
}

void* HudFrameHook(void** vtable, int index) {
    hookedVtable = vtable;
    hookedIndex = index;
    return (void*)&HudFrameStageNotify;
}
