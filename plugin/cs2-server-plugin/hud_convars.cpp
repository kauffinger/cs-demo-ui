#include "hud_convars.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <nlohmann/json.hpp>
#include <utility>

#include "convars.h"
#include "hud_settings.h"
#include "icvar.h"
#include "log.h"
#include "plugin.h"

template <size_t I>
static void OnToggleChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue, const bool* oldValue) {
    HudSetOn((HudToggle)I, *newValue);
    Log("HUD setting %s %d", kHudToggles[I].name, *newValue ? 1 : 0);
}

template <size_t... I>
static std::array<CConVar<bool>, sizeof...(I)> MakeToggleConvars(std::index_sequence<I...>) {
    return {{{kHudToggles[I].name, FCVAR_RELEASE, kHudToggles[I].help, kHudToggles[I].isOnByDefault,
              OnToggleChanged<I>}...}};
}

static std::array<CConVar<bool>, kHudToggleCount> toggleConvars =
    MakeToggleConvars(std::make_index_sequence<kHudToggleCount>());

static void OnHudGraphSecondsChanged(CConVar<float>* convar, CSplitScreenSlot slot, const float* newValue,
                                     const float* oldValue) {
    HudSetGraphSeconds(*newValue);
    Log("HUD graph %.2f s", HudGraphSeconds());
}

static CConVar<float> hud_graph_seconds(kHudGraphSecondsSetting, FCVAR_RELEASE,
                                        "How many seconds the HUD panel's speed graph shows, 2 to 10. Dragging the "
                                        "panel's left edge sets it.",
                                        kHudGraphMinSeconds, true, kHudGraphMinSeconds, true, kHudGraphMaxSeconds,
                                        OnHudGraphSecondsChanged);

static void OnHudKillerPovSecondsChanged(CConVar<float>* convar, CSplitScreenSlot slot, const float* newValue,
                                         const float* oldValue) {
    HudSetKillerPovSeconds(*newValue);
    Log("HUD killer POV: %.1f s before the death", HudKillerPovSeconds());
}

static CConVar<float> hud_killer_pov_seconds(kHudKillerPovSecondsSetting, FCVAR_RELEASE,
                                             "How many seconds before the death KILLER POV in the control panel "
                                             "goes back to, 1 to 30.",
                                             kHudKillerPovDefaultSeconds, true, kHudKillerPovMinSeconds, true,
                                             kHudKillerPovMaxSeconds, OnHudKillerPovSecondsChanged);

static bool isMirroring = false;

struct PanelPlace {
    CachedConVar convar;
    const char* panel;
    const char* home;
    void (*set)(float fractionX, float fractionY);
    bool (*get)(float* fractionX, float* fractionY);
    bool mirrorsDock;
    const char* help;
};

static PanelPlace places[] = {
    {{kHudKeysPositionSetting},
     "keys",
     "docked under the main panel",
     HudSetKeysPanelRightMiddle,
     HudGetKeysPanelRightMiddle,
     false,
     "Position of the HUD keys panel as fractions of the screen size, \"x y\" from 0 0 (top left) to 1 1 (bottom "
     "right). -1 -1 (the default): docked under the main panel, following it."},
    {{kHudButtonsPositionSetting},
     "buttons",
     "docked on the main panel",
     HudSetButtonsPanelRightMiddle,
     HudGetButtonsPanelRightMiddle,
     true,
     "Position of the HUD buttons panel (replay 2 s, the steps) as fractions of the screen size, \"x y\" from 0 0 "
     "(top left) to 1 1 (bottom right). -1 -1 (the default): on top of the main panel, following it."},
    {{kHudControlPanelPositionSetting},
     "control",
     "at the bottom middle of the screen",
     HudSetControlPanelRightMiddle,
     HudGetControlPanelRightMiddle,
     false,
     "Position of the HUD control panel (hud_control_panel 1) as fractions of the screen size, \"x y\" from 0 0 (top "
     "left) to 1 1 (bottom right). -1 -1 (the default): at the bottom middle of the screen."},
};
constexpr int kPlaceCount = (int)(sizeof(places) / sizeof(places[0]));

template <size_t I>
static void OnPlaceChanged(CConVar<Vector2D>* convar, CSplitScreenSlot slot, const Vector2D* newValue,
                           const Vector2D* oldValue) {
    if (isMirroring) {
        return;
    }
    places[I].set(newValue->x, newValue->y);
    if (newValue->x < 0.f || newValue->y < 0.f) {
        Log("HUD %s panel %s", places[I].panel, places[I].home);
    } else {
        Log("HUD %s panel moved to %.3f %.3f", places[I].panel, newValue->x, newValue->y);
    }
}

template <size_t... I>
static std::array<CConVar<Vector2D>, sizeof...(I)> MakePlaceConvars(std::index_sequence<I...>) {
    return {{{places[I].convar.name, FCVAR_RELEASE, places[I].help, Vector2D(-1.f, -1.f), true, Vector2D(-1.f, -1.f),
              true, Vector2D(1.f, 1.f), OnPlaceChanged<I>}...}};
}

static std::array<CConVar<Vector2D>, kPlaceCount> placeConvars =
    MakePlaceConvars(std::make_index_sequence<kPlaceCount>());

static void MirrorPosition(CachedConVar& convar, float x, float y) {
    constexpr float kTolerance = 0.0001f;
    float convarX = 0.f;
    float convarY = 0.f;
    if (!ReadConVarVector2D(convar, &convarX, &convarY) ||
        (fabsf(convarX - x) < kTolerance && fabsf(convarY - y) < kTolerance)) {
        return;
    }
    isMirroring = true;
    WriteConVarVector2D(convar, x, y);
    isMirroring = false;
}

void HudMirrorPanelPositions() {
    for (PanelPlace& place : places) {
        float x = -1.f;
        float y = -1.f;
        if (place.get(&x, &y) || place.mirrorsDock) {
            MirrorPosition(place.convar, x, y);
        }
    }
}

static bool isPanelHiddenInSettings = false;

void HudWriteSettings(nlohmann::json* settings) {
    nlohmann::json& s = *settings;
    for (int i = 0; i < kHudToggleCount; i++) {
        s[kHudToggles[i].name] = HudIsOn((HudToggle)i);
    }
    s[kHudGraphSecondsSetting] = HudGraphSeconds();
    s[kHudKillerPovSecondsSetting] = HudKillerPovSeconds();
    for (const PanelPlace& place : places) {
        float x = 0.f;
        float y = 0.f;
        if (place.get(&x, &y)) {
            s[place.convar.name] = {x, y};
        }
    }
}

static bool ReadPosition(const nlohmann::json& settings, const char* key, float* x, float* y) {
    auto it = settings.find(key);
    if (it == settings.end() || !it->is_array() || it->size() != 2 || !(*it)[0].is_number() || !(*it)[1].is_number()) {
        return false;
    }
    *x = (*it)[0].get<float>();
    *y = (*it)[1].get<float>();
    return true;
}

void HudReadSettings(const nlohmann::json& settings) {
    auto panel = settings.find("csdm_buttons_overlay");
    isPanelHiddenInSettings = panel != settings.end() && panel->is_boolean() && !panel->get<bool>();

    for (const HudToggleSetting& toggle : kHudToggles) {
        auto it = settings.find(toggle.name);
        if (it != settings.end() && it->is_boolean()) {
            CachedConVar convar = {toggle.name};
            WriteConVarBool(convar, it->get<bool>());
        }
    }
    auto seconds = settings.find(kHudGraphSecondsSetting);
    if (seconds != settings.end() && seconds->is_number()) {
        CachedConVar convar = {kHudGraphSecondsSetting};
        WriteConVarFloat(convar, seconds->get<float>());
    }
    auto povSeconds = settings.find(kHudKillerPovSecondsSetting);
    if (povSeconds != settings.end() && povSeconds->is_number()) {
        CachedConVar convar = {kHudKillerPovSecondsSetting};
        WriteConVarFloat(convar, povSeconds->get<float>());
    }

    for (PanelPlace& place : places) {
        float x = 0.f;
        float y = 0.f;
        if (ReadPosition(settings, place.convar.name, &x, &y)) {
            WriteConVarVector2D(place.convar, x, y);
        }
    }
}

bool HudIsPanelHiddenInSettings() { return isPanelHiddenInSettings; }

// Jeff's spectating setup, sent when a demo starts and undone when it stops: the camera stays on a dead player for a
// minute, so the next round starts on them again, and cuts between players at once.
struct SpectatingConVar {
    CachedConVar convar;
    float value;
    float previous;
    bool isChanged;
    bool isKeptFromSaving;
};
static SpectatingConVar spectatingConVars[] = {
    {{"sv_cheats"}, 1.f, 0.f, false, false},
    {{"cl_obs_interp_enable"}, 0.f, 0.f, false, false},
    {{"spec_freeze_time"}, 60.f, 0.f, false, false},
};

// `quit` saves CS2's convars before the plugin hears of it. Without the flag the file leaves this one out, and the next
// start has CS2's default.
static void KeepFromSaving(SpectatingConVar& setting) {
    ConVarRefAbstract convar(setting.convar.ref);
    if ((convar.GetFlags() & FCVAR_ARCHIVE) != 0 && setting.previous != setting.value) {
        convar.RemoveFlags(FCVAR_ARCHIVE);
        setting.isKeptFromSaving = true;
    }
}

static void LetSaveAgain(SpectatingConVar& setting) {
    if (setting.isKeptFromSaving) {
        ConVarRefAbstract(setting.convar.ref).AddFlags(FCVAR_ARCHIVE);
        setting.isKeptFromSaving = false;
    }
}

static void QueueConVar(const char* name, float value) {
    char command[64];
    snprintf(command, sizeof(command), "%s %g", name, value);
    QueueEngineCommand(command);
}

void HudSetSpectatingConVars() {
    for (SpectatingConVar& setting : spectatingConVars) {
        if (setting.isChanged) {
            QueueConVar(setting.convar.name, setting.value);
            continue;
        }
        bool isFound = ReadConVarFloat(setting.convar, &setting.previous);
        setting.isChanged = isFound;
        uint64 flags = isFound ? ConVarRefAbstract(setting.convar.ref).GetFlags() : 0;
        if (isFound) {
            KeepFromSaving(setting);
        }
        QueueConVar(setting.convar.name, setting.value);
        if (isFound) {
            Log("HUD spectating: %s %g, was %g%s%s", setting.convar.name, setting.value, setting.previous,
                (flags & FCVAR_ARCHIVE) != 0 ? ", saved by CS2" : "", (flags & FCVAR_CHEAT) != 0 ? ", cheat" : "");
        } else {
            Log("HUD spectating: %s %g, not found", setting.convar.name, setting.value);
        }
    }
}

void HudRestoreSpectatingConVarsAtQuit() {
    for (SpectatingConVar& setting : spectatingConVars) {
        if (setting.isChanged) {
            setting.isChanged = false;
            LetSaveAgain(setting);
            bool isWritten = WriteConVarFloat(setting.convar, setting.previous);
            Log("HUD spectating: %s back to %g at quit%s", setting.convar.name, setting.previous,
                isWritten ? "" : ", failed");
        }
    }
}

void HudRestoreSpectatingConVars() {
    for (int i = (int)(sizeof(spectatingConVars) / sizeof(spectatingConVars[0])) - 1; i >= 0; i--) {
        SpectatingConVar& setting = spectatingConVars[i];
        if (setting.isChanged) {
            setting.isChanged = false;
            LetSaveAgain(setting);
            QueueConVar(setting.convar.name, setting.previous);
            Log("HUD spectating: %s back to %g", setting.convar.name, setting.previous);
        }
    }
}
