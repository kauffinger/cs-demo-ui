#define _CRT_SECURE_NO_WARNINGS
#include <doctest/doctest.h>

#include <cstring>
#include <string>
#include <vector>

#include "history_test_file.h"
#include "hud_kills.h"
#include "hud_panel_layout.h"
#include "win.h"

namespace {

constexpr float kTick = 1.f / 64.f;

HudFileKill Kill(int tick, int killer, int victim, uint16_t flags = kHudKillInMatch, uint16_t itemDef = 7) {
    HudFileKill kill;
    kill.tick = tick;
    kill.killer = killer;
    kill.victim = victim;
    kill.flags = flags;
    kill.itemDef = itemDef;
    kill.weapon = itemDef == 7 ? "AK-47" : "";
    return kill;
}

}  // namespace

TEST_CASE("kill steps: the fight is the killer's shots up to the kill, no gap over 2 s, none over 10 s back") {
    std::vector<int> shots = {1000, 1006, 1012, 1108, 1200};
    CHECK(HudFightStartTick(shots, 1200, kTick) == 1000);
    shots = {800, 1000, 1100, 1200};
    CHECK(HudFightStartTick(shots, 1200, kTick) == 1000);
    shots = {1000, 1129, 1200};
    CHECK(HudFightStartTick(shots, 1200, kTick) == 1129);
    shots.clear();
    for (int tick = 0; tick <= 1200; tick += 100) {
        shots.push_back(tick);
    }
    CHECK(HudFightStartTick(shots, 1200, kTick) == 600);
    shots = {1000, 1100};
    CHECK(HudFightStartTick(shots, 1200, kTick) == -1);
    shots = {1100, 1136};
    CHECK(HudFightStartTick(shots, 1200, kTick) == 1100);
    shots = {1300};
    CHECK(HudFightStartTick(shots, 1200, kTick) == -1);
    CHECK(HudFightStartTick({}, 1200, kTick) == -1);
    shots = {1190, 1190, 1200};
    CHECK(HudFightStartTick(shots, 1200, kTick) == 1190);
}

TEST_CASE("kill steps: a jump plays from 2 s before the fight, pauses 1 s after the kill") {
    HudLanding landing = HudKillLandingFor(1000, 1200, kTick);
    CHECK(landing.seekTick == 1000 - 128);
    CHECK(landing.pauseTick == 1200 + 64);
    landing = HudKillLandingFor(-1, 1200, kTick);
    CHECK(landing.seekTick == 1200 - 192);
    CHECK(HudKillLandingFor(50, 100, kTick).seekTick == 0);
    landing = HudKillLandingFor(1000, 1200, 1.f / 128.f);
    CHECK(landing.seekTick == 1000 - 256);
    CHECK(landing.pauseTick == 1200 + 128);
}

TEST_CASE("kill steps: the match's kills by a player, not warmup, the world or one's own death") {
    CHECK(HudIsReviewedKill(Kill(100, 0, 1)));
    CHECK_FALSE(HudIsReviewedKill(Kill(100, 0, 1, 0)));
    CHECK_FALSE(HudIsReviewedKill(Kill(100, -1, 1)));
    CHECK_FALSE(HudIsReviewedKill(Kill(100, 1, 1)));
    CHECK(HudIsReviewedKill(Kill(100, 0, 1, kHudKillInMatch | kHudKillTeamKill)));

    CHECK(HudIsGunKill(Kill(100, 0, 1)));
    HudFileKill grenade = Kill(100, 0, 1, kHudKillInMatch, 0);
    grenade.weapon = "HE Grenade";
    CHECK_FALSE(HudIsGunKill(grenade));
    grenade.weapon = "Molotov";
    CHECK_FALSE(HudIsGunKill(grenade));
    grenade.weapon = "Knife";
    CHECK_FALSE(HudIsGunKill(grenade));
    grenade.weapon = "";
    CHECK_FALSE(HudIsGunKill(grenade));
    CHECK_FALSE(HudIsGunKill(Kill(100, 0, 1, kHudKillInMatch, 42)));
    HudFileKill noItem = Kill(100, 0, 1, kHudKillInMatch, 0);
    noItem.weapon = "AWP";
    CHECK(HudIsGunKill(noItem));
}

TEST_CASE("bad shot steps: rifle and Deagle shots in the 2 s up to the shooter's kill or death") {
    CHECK(HudIsDuelGun(7));         // AK-47
    CHECK(HudIsDuelGun(60));        // M4A1-S
    CHECK(HudIsDuelGun(1));         // Desert Eagle
    CHECK_FALSE(HudIsDuelGun(4));   // Glock-18
    CHECK_FALSE(HudIsDuelGun(9));   // AWP
    CHECK_FALSE(HudIsDuelGun(17));  // MAC-10
    CHECK_FALSE(HudIsDuelGun(0));

    auto burst = [](int tick, HudShotVerdict verdict, uint16_t itemDef = 7, bool isInMatch = true) {
        HudIndexedBurst b;
        b.tick = tick;
        b.verdict = verdict;
        b.itemDef = itemDef;
        b.isInMatch = isInMatch;
        return b;
    };
    std::vector<HudIndexedBurst> bursts = {
        burst(500, HudShotVerdict::Moving),                // spam, no kill near
        burst(871, HudShotVerdict::Moving),                // 129 ticks before the kill: out
        burst(872, HudShotVerdict::Moving),                // 128 ticks before: in
        burst(900, HudShotVerdict::Accurate),              // not a bad shot
        burst(950, HudShotVerdict::Moving, 4),             // Glock
        burst(960, HudShotVerdict::InAir, 1),              // Deagle
        burst(980, HudShotVerdict::Recovering, 7, false),  // warmup
        burst(1000, HudShotVerdict::Recovering),           // on the kill's tick
        burst(1001, HudShotVerdict::Moving),               // after it
        burst(1990, HudShotVerdict::Moving),               // before the shooter's death
        burst(2990, HudShotVerdict::Moving),               // before a kill by someone else
        burst(3990, HudShotVerdict::Moving),               // before a warmup kill
    };
    std::vector<HudFileKill> kills = {Kill(1000, 0, 1), Kill(2000, 2, 0), Kill(3000, 1, 2), Kill(4000, 0, 1, 0)};
    CHECK(HudDuelBadShotTicks(bursts, kills, 0, kTick) == std::vector<int>{872, 960, 1000, 1990});
    CHECK(HudDuelBadShotTicks(bursts, {}, 0, kTick).empty());
}

TEST_CASE("kill steps: ◁ ▷ by position, from the kill landed on, else from the tick on screen") {
    std::vector<int> ticks = {1000, 2000, 2000, 3000};
    CHECK(HudNextKill(ticks, 500, -1) == 0);
    CHECK(HudNextKill(ticks, 1000, -1) == 1);
    CHECK(HudNextKill(ticks, 2500, -1) == 3);
    CHECK(HudNextKill(ticks, 3000, -1) == -1);
    CHECK(HudPreviousKill(ticks, 500, -1) == -1);
    CHECK(HudPreviousKill(ticks, 2000, -1) == 2);
    CHECK(HudPreviousKill(ticks, 2999, -1) == 2);
    CHECK(HudNextKill(ticks, 1900, 1) == 2);
    CHECK(HudPreviousKill(ticks, 1900, 1) == 0);
    CHECK(HudNextKill(ticks, 2950, 3) == -1);
    CHECK(HudPreviousKill(ticks, 900, 0) == -1);
    CHECK(HudKillPosition(ticks, 1900, 1) == 2);
    CHECK(HudKillPosition(ticks, 500, -1) == 0);
    CHECK(HudKillPosition(ticks, 2000, -1) == 3);
    HudLanding landing = {872, 1264};
    CHECK(HudKeepsLandedKill(landing, 872 - 64, false));
    CHECK_FALSE(HudKeepsLandedKill(landing, 872 - 65, false));
    CHECK(HudKeepsLandedKill(landing, 1264 + 192, false));
    CHECK_FALSE(HudKeepsLandedKill(landing, 1264 + 193, false));
    CHECK(HudKeepsLandedKill(landing, 99999, true));
}

TEST_CASE("kill line: CS2's clock, the weapon's name and what sets the kill apart") {
    HudFileKill kill = Kill(100, 0, 1, kHudKillInMatch | kHudKillHeadshot | kHudKillWallbang);
    kill.round = 7;
    kill.roundSeconds = 17.9f;
    kill.roundTimeSeconds = 115.f;
    char clock[16];
    HudFormatRoundClock(kill, clock, sizeof(clock));
    CHECK(std::string(clock) == "1:38");
    kill.roundSeconds = 0.f;
    HudFormatRoundClock(kill, clock, sizeof(clock));
    CHECK(std::string(clock) == "1:55");
    kill.roundSeconds = 120.f;
    HudFormatRoundClock(kill, clock, sizeof(clock));
    CHECK(std::string(clock) == "0:00");
    kill.roundSeconds = -1.f;
    HudFormatRoundClock(kill, clock, sizeof(clock));
    CHECK(std::string(clock).empty());
    kill.flags |= kHudKillAfterPlant;
    HudFormatRoundClock(kill, clock, sizeof(clock));
    CHECK(std::string(clock) == "bomb");

    CHECK(HudKillNotes(kill) == "HS \xC2\xB7 wallbang");
    CHECK(HudKillNotes(Kill(100, 0, 1)).empty());
    HudFileKill m4 = Kill(100, 0, 1);
    m4.weapon = "M4A1";
    CHECK(HudKillWeaponName(m4) == "M4A1-S");
    m4.weapon = "M4A4";
    CHECK(HudKillWeaponName(m4) == "M4A4");

    char left[24], right[64];
    kill.flags = kHudKillInMatch | kHudKillHeadshot;
    kill.roundSeconds = 17.9f;
    HudFormatKillLine(kill, left, sizeof(left), right, sizeof(right));
    CHECK(std::string(left) == "R7 1:38");
    CHECK(std::string(right) == "AK-47 \xC2\xB7 HS");
}

TEST_CASE("panel menu: ≡ at the top right, its rows under it, the top line ending left of it") {
    HudPanelOptions options;
    HudPanelGeometry closed = HudPanelGeometryFor(options);
    CHECK(closed.menuToggle.x1 == closed.right);
    CHECK(closed.headerRight < closed.menuToggle.x0);
    CHECK(closed.menu.IsEmpty());
    float y = (closed.menuToggle.y0 + closed.menuToggle.y1) * 0.5f;
    CHECK(HudControlAt(closed, closed.menuToggle.x0 + 1.f, y) == HudControl::MenuToggle);

    options.isMenuOpen = true;
    HudPanelGeometry open = HudPanelGeometryFor(options);
    REQUIRE_FALSE(open.menu.IsEmpty());
    CHECK(open.menu.x1 == open.right);
    CHECK(open.menu.y0 > open.menuToggle.y1);
    HudPanelOptions limited = options;
    limited.menuBounds.y0 = -500.f;
    limited.menuBounds.y1 = open.menu.y1 - 40.f;
    HudPanelGeometry raised = HudPanelGeometryFor(limited);
    CHECK(raised.menu.y1 == doctest::Approx(limited.menuBounds.y1));
    CHECK(raised.menu.y1 - raised.menu.y0 == doctest::Approx(open.menu.y1 - open.menu.y0));
    CHECK(raised.menuToggleRows[kHudMenuToggleRows - 1].y1 <= raised.menu.y1);
    limited.menuBounds.y0 = 10.f;
    limited.menuBounds.y1 = 100.f;
    CHECK(HudPanelGeometryFor(limited).menu.y0 == doctest::Approx(10.f));
    limited.menuBounds.y0 = -500.f;
    limited.menuBounds.y1 = 2000.f;
    CHECK(HudPanelGeometryFor(limited).menu.y0 == open.menu.y0);
    limited.hasMenuPlace = true;
    limited.menuTop = 47.f;
    limited.menuRight = open.right;
    limited.showsSpeed = false;
    CHECK(HudPanelGeometryFor(limited).menu.y0 == doctest::Approx(47.f));
    limited.menuTop = -800.f;
    CHECK(HudPanelGeometryFor(limited).menu.y0 == doctest::Approx(-500.f));
    for (int i = 0; i < kHudMenuToggleRows; i++) {
        const HudRect& row = open.menuToggleRows[i];
        CHECK(HudControlAt(open, (row.x0 + row.x1) * 0.5f, (row.y0 + row.y1) * 0.5f) == kHudMenuToggles[i]);
    }
    CHECK(HudControlAt(open, open.menu.x0 + 2.f, open.menu.y1 - 2.f) == HudControl::MenuArea);
    CHECK(open.panelSizeRow.y0 > open.menuToggleRows[kHudMenuToggleRows - 1].y1);
    CHECK(open.panelSizeRow.y1 <= open.menu.y1);
    CHECK(open.panelSmaller.x1 < open.panelBigger.x0);
    CHECK(open.panelBigger.x1 <= open.menu.x1);
    float middleY = (open.panelSizeRow.y0 + open.panelSizeRow.y1) * 0.5f;
    CHECK(HudControlAt(open, (open.panelSmaller.x0 + open.panelSmaller.x1) * 0.5f, middleY) ==
          HudControl::PanelSmaller);
    CHECK(HudControlAt(open, (open.panelBigger.x0 + open.panelBigger.x1) * 0.5f, middleY) == HudControl::PanelBigger);
    CHECK(HudControlAt(open, open.panelSizeRow.x0 + 20.f, middleY) == HudControl::MenuArea);
    CHECK(HudControlAt(closed, open.panelBigger.x0 + 1.f, middleY) != HudControl::PanelBigger);
    HudPanelOptions pinned = options;
    pinned.hasMenuPlace = true;
    pinned.menuTop = open.menu.y0;
    pinned.menuRight = open.right - 30.f;
    HudPanelGeometry moved = HudPanelGeometryFor(pinned);
    CHECK(moved.menu.x1 == doctest::Approx(open.right - 30.f));
    CHECK(moved.panelBigger.x1 == doctest::Approx(open.panelBigger.x1 - 30.f));
    pinned.menuBounds.x1 = open.right - 50.f;
    CHECK(HudPanelGeometryFor(pinned).menu.x1 == doctest::Approx(open.right - 50.f));
    pinned.menuBounds.x0 = open.right - 100.f;
    CHECK(HudPanelGeometryFor(pinned).menu.x0 == doctest::Approx(open.right - 100.f));
}

TEST_CASE("panel menu: stepping the size keeps the cursor on the − or + it pressed") {
    HudPanelOptions options;
    options.isMenuOpen = true;
    const HudPanelGeometry atStart = HudPanelGeometryFor(options);
    const float panelRight = 1800.f;
    const float panelMiddle = 540.f;
    struct Run {
        HudControl control;
        float startScale;
        int steps;
    };
    for (Run run : {Run{HudControl::PanelBigger, 0.5f, 1}, Run{HudControl::PanelSmaller, 2.f, -1}}) {
        CAPTURE(HudControlName(run.control));
        float scale = run.startScale;
        float left = panelRight - atStart.width * scale;
        float top = panelMiddle - atStart.height * scale * 0.5f;
        const HudRect& button = run.control == HudControl::PanelBigger ? atStart.panelBigger : atStart.panelSmaller;
        float cursorX = left + (button.x0 + button.x1) * 0.5f * scale;
        float cursorY = top + (button.y0 + button.y1) * 0.5f * scale;
        float menuTop = top + atStart.menu.y0 * scale;
        float menuRight = left + atStart.menu.x1 * scale;
        for (int i = 0; i < 15; i++) {
            float next = HudStepOverlayScale(scale, run.steps);
            menuTop = HudScaleAround(menuTop, cursorY, next / scale);
            menuRight = HudScaleAround(menuRight, cursorX, next / scale);
            scale = next;
            left = panelRight - atStart.width * scale;
            top = panelMiddle - atStart.height * scale * 0.5f;
            options.hasMenuPlace = true;
            options.menuTop = (menuTop - top) / scale;
            options.menuRight = (menuRight - left) / scale;
            HudPanelGeometry g = HudPanelGeometryFor(options);
            CHECK(HudControlAt(g, (cursorX - left) / scale, (cursorY - top) / scale) == run.control);
            menuTop = top + g.menu.y0 * scale;
            menuRight = left + g.menu.x1 * scale;
        }
    }
}

TEST_CASE("panel menu: panel size steps by 10% from 50% to 200%") {
    CHECK(HudStepOverlayScale(1.f, 1) == doctest::Approx(1.1f));
    CHECK(HudStepOverlayScale(1.f, -1) == doctest::Approx(0.9f));
    CHECK(HudStepOverlayScale(1.2f, 1) == doctest::Approx(1.3f));
    CHECK(HudStepOverlayScale(1.25f, 1) == doctest::Approx(1.3f));
    CHECK(HudStepOverlayScale(1.25f, -1) == doctest::Approx(1.2f));
    CHECK(HudStepOverlayScale(2.f, 1) == doctest::Approx(2.f));
    CHECK(HudStepOverlayScale(0.5f, -1) == doctest::Approx(0.5f));
    CHECK(HudStepOverlayScale(0.3f, 1) == doctest::Approx(0.5f));
    float size = 0.5f;
    for (int i = 0; i < 15; i++) {
        size = HudStepOverlayScale(size, 1);
    }
    CHECK(size == doctest::Approx(2.f));
}

float FromRight(const HudButtonsPanelGeometry& g, float x) { return g.width - x; }

TEST_CASE("buttons panel: the buttons at its right; without the replay buttons it's narrower") {
    HudButtonsPanelOptions options;
    HudButtonsPanelGeometry with = HudButtonsPanelGeometryFor(options);
    REQUIRE(with.width > 0.f);
    CHECK(with.killLine.IsEmpty());
    CHECK(with.killLineHeight == 0.f);
    CHECK(FromRight(with, with.replayForward[kHudReplayRows - 1].x1) == doctest::Approx(6.f));

    options.showsReplayButtons = false;
    HudButtonsPanelGeometry without = HudButtonsPanelGeometryFor(options);
    for (int row = 0; row < kHudReplayRows; row++) {
        CHECK(without.replayBack[row].IsEmpty());
        CHECK(without.replayForward[row].IsEmpty());
    }
    CHECK(without.stepsRowHeight == 0.f);
    CHECK(without.width < with.width);
    CHECK(FromRight(without, without.nextTick.x1) == doctest::Approx(6.f));
    float y = (with.replayBack[0].y0 + with.replayBack[0].y1) * 0.5f;
    CHECK(HudButtonsPanelControlAt(without, with.replayBack[0].x0 + 2.f, y) != HudControl::ReplayBack);

    options.showsReplayButtons = true;
    options.showsTickSteps = false;
    HudButtonsPanelGeometry replayOnly = HudButtonsPanelGeometryFor(options);
    CHECK(replayOnly.previousTick.IsEmpty());
    CHECK(replayOnly.nextTick.IsEmpty());
    CHECK(replayOnly.width > 0.f);
    options.showsReplayButtons = false;
    CHECK(HudButtonsPanelGeometryFor(options).width == 0.f);
}

TEST_CASE("buttons panel: the steps in a row of their own above, at the left; the bottom row stays put") {
    HudButtonsPanelOptions options;
    HudButtonsPanelGeometry without = HudButtonsPanelGeometryFor(options);
    CHECK(without.previousStep.IsEmpty());
    CHECK(without.nextStep.IsEmpty());
    CHECK(without.width <= 360.f);
    options.showsSteps = true;
    HudButtonsPanelGeometry g = HudButtonsPanelGeometryFor(options);
    REQUIRE_FALSE(g.previousStep.IsEmpty());
    CHECK(g.width == without.width);
    CHECK(g.stepsRowHeight > 0.f);
    CHECK(g.AboveHeight() == g.stepsRowHeight);
    CHECK(g.previousStep.x0 == doctest::Approx(6.f));
    CHECK(g.previousStep.x1 == g.stepLabel.x0);
    CHECK(g.stepLabel.x1 == g.nextStep.x0);
    CHECK(g.nextStep.y1 < g.nextTick.y0);
    CHECK(g.previousStep.y0 >= -g.AboveHeight());
    CHECK(g.nextTick.x0 == without.nextTick.x0);
    CHECK(g.replayBack[0].x0 == without.replayBack[0].x0);
    float y = (g.nextStep.y0 + g.nextStep.y1) * 0.5f;
    CHECK(HudButtonsPanelControlAt(g, (g.previousStep.x0 + g.previousStep.x1) * 0.5f, y) == HudControl::PreviousStep);
    CHECK(HudButtonsPanelControlAt(g, (g.nextStep.x0 + g.nextStep.x1) * 0.5f, y) == HudControl::NextStep);
    CHECK(HudButtonsPanelControlAt(g, (g.stepLabel.x0 + g.stepLabel.x1) * 0.5f, y) == HudControl::None);

    options.showsReplayButtons = false;
    HudButtonsPanelGeometry tickOnly = HudButtonsPanelGeometryFor(options);
    CHECK(tickOnly.stepsRowHeight == 0.f);
    CHECK(tickOnly.nextStep.y0 == tickOnly.nextTick.y0);
    CHECK(tickOnly.nextStep.x1 < tickOnly.previousTick.x0);
    options.hasKillLine = true;
    options.showsReplayButtons = true;
    CHECK(HudButtonsPanelGeometryFor(options).width == doctest::Approx(360.f));
}

TEST_CASE("kill line: above the steps, across the panel with nothing to click; the buttons stay put") {
    HudButtonsPanelOptions options;
    options.showsSteps = true;
    HudButtonsPanelGeometry without = HudButtonsPanelGeometryFor(options);
    options.hasKillLine = true;
    HudButtonsPanelGeometry g = HudButtonsPanelGeometryFor(options);
    CHECK(g.killLineHeight == kHudKillLineHeight);
    CHECK(g.stepsRowHeight > 0.f);
    CHECK(g.killLine.y1 == -g.stepsRowHeight);
    CHECK(g.killLine.y0 == -g.stepsRowHeight - kHudKillLineHeight);
    CHECK(g.killLine.y1 <= g.previousStep.y0);
    CHECK(g.killLine.y0 == -g.AboveHeight());
    CHECK(g.killLine.x1 == g.width);
    CHECK(g.width >= 360.f);
    float y = (g.killLine.y0 + g.killLine.y1) * 0.5f;
    for (float x = g.killLine.x0 + 1.f; x < g.killLine.x1; x += 10.f) {
        CHECK(HudButtonsPanelControlAt(g, x, y) == HudControl::None);
    }
    CHECK(g.rowHeight == without.rowHeight);
    CHECK(g.nextTick.y0 == without.nextTick.y0);
    CHECK(FromRight(g, g.nextTick.x0) == doctest::Approx(FromRight(without, without.nextTick.x0)));
    CHECK(FromRight(g, g.previousTick.x0) == doctest::Approx(FromRight(without, without.previousTick.x0)));
    options.showsTickSteps = false;
    CHECK(HudButtonsPanelGeometryFor(options).killLine.IsEmpty());
    CHECK(std::string(HudControlName(HudControl::MenuToggle)) == "menu");
}

TEST_CASE("buttons panel: docked on top of the main panel, right edges lined up, and back there when dropped near") {
    HudRect main = {1200.f, 400.f, 1560.f, 684.f};
    HudRect row = HudDockedButtonsRow(main, 220.f, 28.f, 22.f, 2.f, 1920.f, 1080.f);
    CHECK(row.x1 == main.x1);
    CHECK(row.x0 == main.x1 - 220.f);
    CHECK(row.y1 == main.y0 - 2.f);
    CHECK(row.y0 == main.y0 - 30.f);
    HudRect top = {1200.f, 10.f, 1560.f, 294.f};
    row = HudDockedButtonsRow(top, 220.f, 28.f, 22.f, 2.f, 1920.f, 1080.f);
    CHECK(row.y0 == 22.f);
    HudRect left = {-50.f, 400.f, 100.f, 684.f};
    row = HudDockedButtonsRow(left, 220.f, 28.f, 22.f, 2.f, 1920.f, 1080.f);
    CHECK(row.x0 == 0.f);

    CHECK(HudIsNearDock(1560.f, 370.f, 1560.f, 370.f, 1.f));
    CHECK(HudIsNearDock(1570.f, 362.f, 1560.f, 370.f, 1.f));
    CHECK_FALSE(HudIsNearDock(1575.f, 370.f, 1560.f, 370.f, 1.f));
    CHECK(HudIsNearDock(1575.f, 370.f, 1560.f, 370.f, 1.5f));
    CHECK_FALSE(HudIsNearDock(1560.f, 300.f, 1560.f, 370.f, 1.f));
}

TEST_CASE("the data folder: LOCALAPPDATA's cs-demo-ui, none without it") {
    std::wstring before = GetEnv(L"LOCALAPPDATA");
    SetEnvironmentVariableW(L"LOCALAPPDATA", L"C:\\Users\\a\\AppData\\Local");
    CHECK(HudDataFolder() == L"C:\\Users\\a\\AppData\\Local\\cs-demo-ui");
    SetEnvironmentVariableW(L"LOCALAPPDATA", nullptr);
    CHECK(HudDataFolder().empty());
    SetEnvironmentVariableW(L"LOCALAPPDATA", before.empty() ? nullptr : before.c_str());
}

namespace {

// Player 0 holds an AK-47 and speeds up by 40 u/s a tick from tick 1020: 60 u/s there, 100 on 1021.
std::string SeenShotFile() {
    std::vector<TestPlayer> players = {{76561198000000001ull, 3, "killer", {}},
                                       {76561198000000002ull, 4, "victim", {}}};
    for (TestPlayer& player : players) {
        for (int tick = 1000; tick < 1050; tick++) {
            HudFileRecord record;
            record.isPresent = true;
            record.isAlive = tick < 1040;
            record.hasVelocity = true;
            record.itemDef = 7;
            float speed = 60.f + 40.f * (float)(tick - 1020);
            record.vx = tick < 1020 ? 0.f : speed * 0.6f;
            record.vy = tick < 1020 ? 0.f : speed * 0.8f;
            player.records.push_back(record);
        }
    }
    return WriteTestFile("hud_test_seen_shot.hudhist", TestFileBytes(1000, 50, players));
}

}  // namespace

TEST_CASE("victim's view: the shot that killed is the killer's last by the kill's tick, at most a tick before") {
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(SeenShotFile().c_str(), &error));
    std::vector<int> shots = {1010, 1020};

    HudKillShot shot = HudKillShotOf(file, Kill(1020, 0, 1), shots);
    CHECK(shot.fileTick == 1020);
    CHECK(shot.speed == doctest::Approx(60.f));
    CHECK(shot.hasThreshold);
    CHECK(shot.threshold == doctest::Approx(0.34f * 215.f));
    CHECK(HudKillShotOf(file, Kill(1021, 0, 1), shots).fileTick == 1020);

    CHECK(HudKillShotOf(file, Kill(1022, 0, 1), shots).fileTick == -1);
    CHECK(HudKillShotOf(file, Kill(1009, 0, 1), shots).fileTick == -1);
    CHECK(HudKillShotOf(file, Kill(1020, 0, 1), {}).fileTick == -1);
    HudFileKill grenade = Kill(1020, 0, 1, kHudKillInMatch, 0);
    grenade.weapon = "HE Grenade";
    CHECK(HudKillShotOf(file, grenade, shots).fileTick == -1);

    file.Close();
}

TEST_CASE("victim's view: a shot fired scoped keeps the scoped limit, though its tick ends unscoped") {
    constexpr float kScoped = 0.34f * 100.f;
    constexpr float kUnscoped = 0.34f * 200.f;
    std::vector<TestPlayer> players = {{76561198000000001ull, 3, "killer", {}},
                                       {76561198000000002ull, 4, "victim", {}}};
    for (TestPlayer& player : players) {
        for (int tick = 1000; tick < 1050; tick++) {
            HudFileRecord record;
            record.isPresent = record.isAlive = record.hasVelocity = true;
            record.itemDef = 9;
            record.isScoped = tick < 1020;
            record.weaponMode = tick < 1020 ? 1 : 0;
            player.records.push_back(record);
        }
    }
    constexpr uint16_t kModeSecondary = 1u << 2;
    for (int mode : {1, 0, -1}) {
        for (int tick : {1020, 1030}) {
            CAPTURE(mode);
            CAPTURE(tick);
            std::vector<TestShot> shots;
            if (mode >= 0) {
                shots.push_back({0, tick, 9, mode == 1 ? kModeSecondary : (uint16_t)0, {}});
            }
            HudHistoryFile file;
            std::string error;
            std::string path =
                WriteTestFile("hud_test_scoped_kill.hudhist", TestFileBytes(1000, 50, players, shots, {}, 5));
            REQUIRE(file.Open(path.c_str(), &error));
            bool isScoped = mode == 1 || (mode == -1 && tick == 1020);
            HudKillShot shot = HudKillShotOf(file, Kill(tick, 0, 1), {tick});
            CHECK(shot.fileTick == tick);
            CHECK(shot.threshold == doctest::Approx(isScoped ? kScoped : kUnscoped));
            file.Close();
        }
    }
}

TEST_CASE("victim's view: the screen drew the killer their latency before the shot, between two ticks") {
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(SeenShotFile().c_str(), &error));
    CHECK(HudSeenTick(1024, 3.75f) == doctest::Approx(1020.25f));

    float speed = -1.f;
    REQUIRE(HudFileSpeedAt(file, 0, 1020.f, &speed));
    CHECK(speed == doctest::Approx(60.f));
    REQUIRE(HudFileSpeedAt(file, 0, 1020.25f, &speed));
    CHECK(speed == doctest::Approx(70.f));
    REQUIRE(HudFileSpeedAt(file, 0, 1019.5f, &speed));
    CHECK(speed == doctest::Approx(30.f));

    REQUIRE(HudFileSpeedAt(file, 0, 1039.5f, &speed));
    CHECK(speed == doctest::Approx(60.f + 40.f * 19.f));
    CHECK_FALSE(HudFileSpeedAt(file, 0, 1040.f, &speed));
    CHECK_FALSE(HudFileSpeedAt(file, 0, 990.f, &speed));
    CHECK_FALSE(HudFileSpeedAt(file, 2, 1020.f, &speed));
    CHECK_FALSE(HudFileSpeedAt(file, -1, 1020.f, &speed));
    file.Close();
}

TEST_CASE("victim's view: its line sits above the kill line, and only with one") {
    HudButtonsPanelOptions options;
    options.hasKillLine = true;
    HudButtonsPanelGeometry kill = HudButtonsPanelGeometryFor(options);
    CHECK(kill.seenLine.IsEmpty());
    CHECK(kill.seenLineHeight == 0.f);

    options.hasSeenLine = true;
    HudButtonsPanelGeometry g = HudButtonsPanelGeometryFor(options);
    CHECK(g.seenLineHeight == kHudSeenLineHeight);
    CHECK(g.seenLine.y1 == g.killLine.y0);
    CHECK(g.seenLine.y0 == -g.AboveHeight());
    CHECK(g.AboveHeight() == kill.AboveHeight() + kHudSeenLineHeight);
    CHECK(g.seenLine.x1 == g.width);
    CHECK(g.killLine.y0 == kill.killLine.y0);
    CHECK(g.killLine.x1 == kill.killLine.x1);

    options.hasKillLine = false;
    CHECK(HudButtonsPanelGeometryFor(options).seenLine.IsEmpty());
    CHECK(HudButtonsPanelGeometryFor(options).AboveHeight() == kill.AboveHeight() - kHudKillLineHeight);
}

static HudFileKill RoundKill(int tick, int killer, int victim, int round) {
    HudFileKill kill = Kill(tick, killer, victim);
    kill.round = round;
    return kill;
}

static std::vector<HudKillStop> KillStopsOf(const std::vector<HudFileKill>& kills) {
    std::vector<HudKillStop> stops;
    for (const HudFileKill& kill : kills) {
        if (HudIsReviewedKill(kill)) {
            HudKillStop stop;
            stop.kill = kill;
            stop.killer = kill.killer;
            stop.victim = kill.victim;
            stops.push_back(stop);
        }
    }
    return stops;
}

TEST_CASE("killer POV: 5 s before the death by default, paused a second after it, kept within the demo") {
    HudLanding landing = HudLandingBefore(1000, kHudKillerPovDefaultSeconds, kTick);
    CHECK(landing.seekTick == 1000 - 320);
    CHECK(landing.pauseTick == 1064);
    CHECK(HudLandingBefore(100, 5.f, kTick).seekTick == 0);
    CHECK(HudLandingBefore(2000, 10.f, 1.f / 128.f).seekTick == 2000 - 1280);
    CHECK(HudLandingBefore(1000, kHudDuelLeadSeconds, kTick).seekTick == landing.seekTick);
}

TEST_CASE("killer POV: the death this round of the player on screen, or of the one watched before") {
    std::vector<HudFileKill> kills = {RoundKill(100, 1, 2, 1), RoundKill(200, 3, 4, 1), RoundKill(900, 2, 4, 2),
                                      RoundKill(950, 5, 6, 2)};
    std::vector<HudKillStop> stops = KillStopsOf(kills);
    CHECK(HudKillerPovDeath(kills, stops, 4, false, -1, 199) == -1);
    CHECK(HudKillerPovDeath(kills, stops, 4, false, -1, 300) == 1);
    CHECK(HudKillerPovDeath(kills, stops, 4, false, 6, 960) == 2);
    CHECK(HudKillerPovDeath(kills, stops, 7, false, -1, 5000) == -1);
    CHECK(HudKillerPovDeath(kills, stops, 9, false, 4, 960) == -1);
    CHECK(HudKillerPovDeath(kills, stops, 4, true, -1, 960) == -1);
    CHECK(HudKillerPovDeath(kills, stops, 2, true, 4, 920) == 2);
    CHECK(HudKillerPovDeath(kills, stops, -1, false, 4, 920) == 2);
    CHECK(HudKillerPovDeath(kills, stops, 3, true, 4, 960) == 2);
    CHECK(HudKillerPovDeath(kills, stops, 3, true, 2, 960) == -1);
    CHECK(HudKillerPovDeath(kills, stops, 4, true, 4, 960) == -1);
    CHECK(HudKillerPovDeath(kills, stops, 1, true, 6, 940) == -1);
}

TEST_CASE("killer POV: none for a death by the world or their own hand, nor an earlier round's kill") {
    for (int killer : {-1, 4}) {
        CAPTURE(killer);
        std::vector<HudFileKill> kills = {RoundKill(100, 2, 4, 1), RoundKill(850, 1, 3, 2),
                                          RoundKill(900, killer, 4, 2)};
        std::vector<HudKillStop> stops = KillStopsOf(kills);
        REQUIRE(stops.size() == 2);
        CHECK(HudKillerPovDeath(kills, stops, 4, false, -1, 950) == -1);
        CHECK(HudKillerPovDeath(kills, stops, 1, true, 4, 950) == -1);
        CHECK(HudKillerPovDeath(kills, stops, 4, false, -1, 860) == -1);
        CHECK(HudKillerPovDeath(kills, stops, 1, true, 3, 950) == 1);
    }
}

TEST_CASE("steps: the player's kills and deaths, kills or deaths; none without a player") {
    std::vector<HudFileKill> kills = {RoundKill(100, 1, 2, 1), RoundKill(200, 3, 1, 1), RoundKill(900, 2, 4, 2),
                                      RoundKill(950, 1, 3, 2), RoundKill(990, -1, 1, 2)};
    std::vector<HudKillStop> stops = KillStopsOf(kills);
    REQUIRE(stops.size() == 4);
    CHECK(HudStepStops(stops, HudStepMode::Duels, 1) == std::vector<int>{0, 1, 3});
    CHECK(HudStepStops(stops, HudStepMode::Duels, 4) == std::vector<int>{2});
    CHECK(HudStepStops(stops, HudStepMode::Duels, 7).empty());
    CHECK(HudStepStops(stops, HudStepMode::Kills, 1) == std::vector<int>{0, 3});
    CHECK(HudStepStops(stops, HudStepMode::Kills, 4).empty());
    CHECK(HudStepStops(stops, HudStepMode::Deaths, 1) == std::vector<int>{1});
    CHECK(HudStepStops(stops, HudStepMode::Deaths, 4) == std::vector<int>{2});
    CHECK(HudStepStops(stops, HudStepMode::BadShots, 1).empty());
    for (int mode = 0; mode < kHudStepModeCount; mode++) {
        CHECK(HudStepStops(stops, (HudStepMode)mode, -1).empty());
    }
}
