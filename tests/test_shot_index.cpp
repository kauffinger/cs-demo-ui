#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "hud_panel_layout.h"
#include "hud_shot_index.h"
#include "hud_shots.h"
#include "hud_velocity.h"
#include "hud_weapon.h"

namespace {

HudFileRecord Ak(float speed, int shots = 0, int onGround = 1, uint16_t pawn = 104) {
    HudFileRecord r;
    r.isPresent = true;
    r.isAlive = true;
    r.hasVelocity = true;
    r.hasButtons = true;
    r.vx = speed;
    r.itemDef = 7;
    r.pawnIndex = pawn;
    r.isOnGround = onGround;
    r.isScoped = 0;
    r.weaponMode = 0;
    r.shots = shots;
    return r;
}

HudFileRecord Dead() {
    HudFileRecord r;
    r.isPresent = true;
    r.isAlive = false;
    return r;
}

}  // namespace

TEST_CASE("burst index: each burst's first shot with the shot row's verdict and final timing") {
    HudBurstIndexer indexer;
    int tick = 1000;
    for (int i = 0; i < 20; i++) {
        indexer.Add(Ak(200.f), tick++);
    }
    int movingShot = tick;
    indexer.Add(Ak(200.f, 1), tick++);
    indexer.Add(Ak(150.f), tick++);
    indexer.Add(Ak(100.f), tick++);
    indexer.Add(Ak(70.f), tick++);
    for (int i = 0; i < 40; i++) {
        indexer.Add(Ak(0.f), tick++);
    }
    int accurateShot = tick;
    indexer.Add(Ak(0.f, 1), tick++);
    indexer.Add(Ak(0.f), tick++);
    indexer.Add(Ak(0.f, 1), tick++);
    indexer.Add(Ak(0.f, 1), tick++);
    for (int i = 0; i < 40; i++) {
        indexer.Add(Ak(0.f), tick++);
    }
    int airShot = tick;
    indexer.Add(Ak(240.f, 1, 0), tick++);
    for (int i = 0; i < 40; i++) {
        indexer.Add(Ak(240.f, 0, 0), tick++);
    }

    const std::vector<HudIndexedBurst>& bursts = indexer.Bursts();
    REQUIRE(bursts.size() == 3);
    CHECK(bursts[0].tick == movingShot);
    CHECK(bursts[0].verdict == HudShotVerdict::Moving);
    CHECK(bursts[0].ticksUntilAccurate == 3);
    CHECK(bursts[0].itemDef == 7);
    CHECK(bursts[1].tick == accurateShot);
    CHECK(bursts[1].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[1].burstShots == 3);
    CHECK(bursts[1].ticksAccurateBefore == 41);
    CHECK(bursts[2].tick == airShot);
    CHECK(bursts[2].verdict == HudShotVerdict::InAir);
    CHECK(bursts[2].ticksUntilAccurate == kHudKeptMoving);
    CHECK(HudIsBadShot(bursts[0].verdict));
    CHECK_FALSE(HudIsBadShot(bursts[1].verdict));
    CHECK(HudIsBadShot(bursts[2].verdict));
}

TEST_CASE("burst index: speed coverage distinguishes stationary shots from missing or contradictory data") {
    HudBurstIndexer index;
    index.Add(Ak(0.f), 1);
    index.Add(Ak(0.f, 1), 2);
    CHECK(index.HasReliableSpeeds());
    HudFileRecord missing = Ak(0.f, 1);
    missing.hasVelocity = false;
    missing.isInMatch = false;
    index.Add(missing, 3);
    CHECK(index.HasReliableSpeeds());
    missing.isInMatch = true;
    index.Add(missing, 4);
    index.Add(Ak(200.f), 5);
    CHECK_FALSE(index.HasReliableSpeeds());

    HudBurstIndexer zeros;
    HudFileShot shot;
    shot.itemDef = 7;
    shot.record.hasExtra = true;
    shot.record.inaccuracyMove = 0.1f;
    shot.record.inaccuracy = 0.11f;
    zeros.Add(Ak(0.f), 1);
    zeros.Add(Ak(0.f, 1), 2, &shot);
    CHECK_FALSE(zeros.HasReliableSpeeds());
    zeros.Add(Ak(100.f), 3);
    CHECK(zeros.HasReliableSpeeds());
}

TEST_CASE("burst index: the firing item survives death and same-tick switches") {
    HudFileShot shot;
    shot.itemDef = 7;
    shot.record.hasExtra = true;
    shot.record.inaccuracyMove = 0.1f;
    shot.record.inaccuracy = 0.11f;
    for (bool died : {false, true}) {
        HudBurstIndexer index;
        index.Add(Ak(180.f), 1);
        HudFileRecord at = Ak(180.f, 1);
        at.isAlive = !died;
        at.itemDef = died ? 0 : 44;
        shot.isShooterDying = died;
        index.Add(at, 2, &shot);
        REQUIRE(index.Bursts().size() == 1);
        CHECK(index.Bursts()[0].itemDef == 7);
        CHECK(index.Bursts()[0].verdict == HudShotVerdict::Moving);
    }
}

TEST_CASE("burst index: the same bursts as a live tracker given the same frames") {
    HudBurstIndexer indexer;
    HudShotTracker live;
    std::vector<int> liveBursts;
    HudShotLimit previous;
    bool hasPrevious = false;
    unsigned seed = 7;
    for (int tick = 0; tick < 8000; tick++) {
        seed = seed * 1103515245u + 12345u;
        float speed = (float)((seed >> 8) % 230);
        int shots = ((seed >> 20) % 23) == 0 ? 1 : 0;
        int ground = ((seed >> 4) % 31) == 0 ? 0 : 1;
        HudFileRecord r = Ak(speed, shots, ground);
        indexer.Add(r, tick);
        float threshold = GetHudAccuracyThreshold(215.f);
        HudShotLimit limit = {true, threshold};
        HudRecoveryInput ak;
        ak.itemDef = 7;
        live.Update(tick, speed, threshold, true, ground, shots, hasPrevious ? previous : limit, false, ak);
        previous = limit;
        hasPrevious = true;
        if (live.LatestBurst().hasShot && (liveBursts.empty() || liveBursts.back() != live.LatestBurst().tick)) {
            liveBursts.push_back(live.LatestBurst().tick);
        }
    }
    REQUIRE(indexer.Bursts().size() == liveBursts.size());
    REQUIRE(liveBursts.size() > 100);
    for (size_t i = 0; i < liveBursts.size(); i++) {
        CHECK(indexer.Bursts()[i].tick == liveBursts[i]);
    }
    const HudIndexedBurst& last = indexer.Bursts().back();
    CHECK(last.verdict == live.LatestBurst().verdict);
    CHECK(last.burstShots == live.LatestBurst().burstShots);
    CHECK(last.ticksAccurateBefore == live.LatestBurst().ticksAccurateBefore);
    CHECK(last.ticksUntilAccurate == live.LatestBurst().ticksUntilAccurate);
}

TEST_CASE("burst index: ticks the demo skipped are a gap a spray goes on across, as live") {
    HudBurstIndexer indexer;
    int tick = 40590;
    for (; tick < 40597; tick++) {
        indexer.Add(Ak(0.f), tick);
    }
    indexer.Add(Ak(0.f, 1), tick++);
    for (; tick < 40610; tick++) {
        indexer.Add(Ak(0.f, tick == 40603 ? 1 : 0), tick);
    }
    indexer.Add(Ak(0.f, 1), tick++);
    HudFileRecord missing;
    indexer.Add(missing, tick++);
    indexer.Add(missing, tick++);
    for (; tick < 40616; tick++) {
        indexer.Add(Ak(0.f), tick);
    }
    indexer.Add(Ak(0.f, 1), tick++);
    REQUIRE(indexer.Bursts().size() == 1);
    CHECK(indexer.Bursts()[0].tick == 40597);
    CHECK(indexer.Bursts()[0].burstShots == 4);
}

TEST_CASE("burst index: death, a new pawn or a long gap start the tracker over") {
    HudBurstIndexer indexer;
    int tick = 0;
    for (int i = 0; i < 10; i++) {
        indexer.Add(Ak(200.f), tick++);
    }
    indexer.Add(Ak(200.f, 1), tick++);
    indexer.Add(Dead(), tick++);
    indexer.Add(Ak(200.f, 0, 1, 200), tick++);
    for (int i = 0; i < 5; i++) {
        indexer.Add(Ak(0.f, 0, 1, 200), tick++);
    }
    indexer.Add(Ak(0.f, 1, 1, 200), tick++);
    tick += kHudMaxTickJump + 10;
    indexer.Add(Ak(0.f, 1, 1, 200), tick++);

    const std::vector<HudIndexedBurst>& bursts = indexer.Bursts();
    REQUIRE(bursts.size() == 3);
    CHECK(bursts[0].verdict == HudShotVerdict::Moving);
    CHECK(bursts[0].ticksUntilAccurate == kHudTimingPending);
    CHECK(bursts[1].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[1].ticksAccurateBefore == 5);
    CHECK(bursts[2].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[2].ticksAccurateBefore == -1);
}

TEST_CASE("burst index: a death on the same pawn, or more than 32 ticks unseen, start over; 32 don't") {
    auto timing = [](int apart, bool dies) {
        HudBurstIndexer indexer;
        int tick = 0;
        for (; tick < 10; tick++) {
            indexer.Add(Ak(200.f), tick);
        }
        indexer.Add(Ak(200.f, 1), tick);
        if (dies) {
            indexer.Add(Dead(), tick + 1);
        }
        for (int t = tick + apart; t < tick + apart + 5; t++) {
            indexer.Add(Ak(0.f), t);
        }
        REQUIRE(indexer.Bursts().size() == 1);
        return indexer.Bursts()[0].ticksUntilAccurate;
    };
    CHECK(timing(1, false) >= 0);
    CHECK(timing(2, true) == kHudTimingPending);
    CHECK(timing(kHudMaxTickJump, false) == kHudTimingUnknown);
    CHECK(timing(kHudMaxTickJump + 1, false) == kHudTimingPending);
}

TEST_CASE("bad shot steps: from the tick on screen, or from the shot landed on") {
    std::vector<int> ticks = {100, 500, 900};
    CHECK(HudPreviousBadShot(ticks, 520, -1) == 500);
    CHECK(HudPreviousBadShot(ticks, 500, -1) == 500);
    CHECK(HudPreviousBadShot(ticks, 99, -1) == -1);
    CHECK(HudNextBadShot(ticks, 520, -1) == 900);
    CHECK(HudNextBadShot(ticks, 500, -1) == 900);
    CHECK(HudNextBadShot(ticks, 900, -1) == -1);
    CHECK(HudBadShotPosition(ticks, 99, -1) == 0);
    CHECK(HudBadShotPosition(ticks, 520, -1) == 2);
    CHECK(HudBadShotPosition(ticks, 5000, -1) == 3);
    CHECK(HudPreviousBadShot(ticks, 532, 500) == 100);
    CHECK(HudNextBadShot(ticks, 532, 500) == 900);
    CHECK(HudBadShotPosition(ticks, 532, 500) == 2);
    CHECK(HudPreviousBadShot(ticks, 700, 600) == 500);
    CHECK(HudNextBadShot(ticks, 700, 600) == 900);
    CHECK(HudBadShotPosition(ticks, 700, 600) == 2);
    std::vector<int> none;
    CHECK(HudPreviousBadShot(none, 100, -1) == -1);
    CHECK(HudNextBadShot(none, 100, -1) == -1);
    CHECK(HudBadShotPosition(none, 100, -1) == 0);
}

TEST_CASE("bad shot landing: from 1.5 s before, paused 0.5 s after, when the timing is final") {
    HudLanding landing = HudLandingFor(5000);
    CHECK(landing.seekTick == 5000 - 96);
    CHECK(landing.pauseTick == 5000 + kHudLateStopTicks);
    CHECK(HudLandingFor(40).seekTick == 0);
}

TEST_CASE("bad shot landing: the shot landed on is kept through the seek's pass by its keyframe") {
    CHECK(HudKeepsLandedShot(130390, 132000, true));
    CHECK(HudKeepsLandedShot(130390, 129220, true));
    CHECK(HudKeepsLandedShot(130390, 130295, true));
    CHECK(HudKeepsLandedShot(130390, 130422, false));
    CHECK_FALSE(HudKeepsLandedShot(130390, 130390 + 193, false));
    CHECK_FALSE(HudKeepsLandedShot(130390, 129220, false));
    CHECK_FALSE(HudKeepsLandedShot(-1, 130390, true));
    std::vector<int> ticks = {129769, 129959, 130390};
    int landed = -1;
    int tick = 132000;
    std::vector<int> landedOn;
    for (int click = 0; click < 3; click++) {
        int target = HudPreviousBadShot(ticks, tick, landed);
        REQUIRE(target >= 0);
        landed = target;
        HudLanding landing = HudLandingFor(target);
        for (int seen : {tick, 129220, landing.seekTick + 1}) {
            if (!HudKeepsLandedShot(landed, seen, true)) {
                landed = -1;
            }
        }
        tick = landing.pauseTick;
        if (!HudKeepsLandedShot(landed, tick, false)) {
            landed = -1;
        }
        landedOn.push_back(target);
    }
    CHECK(landedOn == std::vector<int>{130390, 129959, 129769});
}

TEST_CASE("shot tracker: an older burst is still there for the graph's hover") {
    HudShotTracker tracker;
    const int bursts = kHudKeptBursts + 10;
    const int latest = bursts - 1;
    for (int burst = 0; burst < bursts; burst++) {
        int shot = 100 + burst * 30;
        for (int t = shot - 10; t < shot; t++) {
            tracker.Update(t, 200.f, 73.1f, true, 1, 0);
        }
        tracker.Update(shot, 200.f, 73.1f, true, 1, 1);
        tracker.Update(shot + 1, 150.f, 73.1f, true, 1, 0);
        tracker.Update(shot + 2, 10.f, 73.1f, true, 1, 0);
    }
    REQUIRE(tracker.BurstAt(100 + latest * 30) != nullptr);
    CHECK(tracker.BurstAt(100 + latest * 30) == &tracker.LatestBurst());
    const HudBurst* older = tracker.BurstAt(100 + (latest - 4) * 30 + 1);
    REQUIRE(older != nullptr);
    CHECK(older->tick == 100 + (latest - 4) * 30);
    CHECK(older->verdict == HudShotVerdict::Moving);
    CHECK(older->ticksUntilAccurate == 2);
    CHECK(tracker.BurstAt(100 + (latest - kHudKeptBursts) * 30) != nullptr);
    CHECK(tracker.BurstAt(100 + (latest - kHudKeptBursts - 1) * 30) == nullptr);
    CHECK(tracker.BurstAt(50) == nullptr);
    HudShotTracker empty;
    CHECK(empty.BurstAt(100) == nullptr);
}

TEST_CASE("bad shot landing: paused there, the row stays on the shot landed on after a new tap") {
    HudShotTracker tracker;
    for (int t = 1000 - 20; t < 1000; t++) {
        tracker.Update(t, 250.f, 82.f, true, 0, 0);
    }
    tracker.Update(1000, 250.f, 82.f, true, 0, 1);
    for (int t = 1001; t <= 1032; t++) {
        tracker.Update(t, t < 1010 ? 200.f : 10.f, 82.f, true, 1, t == 1025 ? 1 : 0);
    }
    REQUIRE(tracker.LatestBurst().tick == 1025);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Accurate);
    const HudBurst* landed = HudLandedBurst(tracker, 1000);
    REQUIRE(landed != nullptr);
    CHECK(landed->tick == 1000);
    CHECK(landed->verdict == HudShotVerdict::InAir);
    REQUIRE(HudLandedBurst(tracker, 1001) != nullptr);
    CHECK(HudLandedBurst(tracker, 1001)->tick == 1000);
    CHECK(HudLandedBurst(tracker, 1025) == &tracker.LatestBurst());
    CHECK(HudLandedBurst(tracker, 1010) == nullptr);
    CHECK(HudLandedBurst(tracker, -1) == nullptr);
}

TEST_CASE("shot markers: a click takes the nearest within reach, the newest on a tie") {
    HudMarkerHit markers[3] = {{100.f, 50.f, 10}, {104.f, 50.f, 12}, {104.f, 50.f, 13}};
    CHECK(HudMarkerAt(markers, 3, 100.5f, 50.f) == 0);
    CHECK(HudMarkerAt(markers, 3, 104.f, 51.f) == 2);
    CHECK(HudMarkerAt(markers, 3, 104.f + kHudMarkerHitRadius + 0.1f, 50.f) == -1);
    CHECK(HudMarkerAt(markers, 0, 100.f, 50.f) == -1);
}

TEST_CASE("buttons panel: the tick steps sit between the replay buttons, apart from them and the edge") {
    HudButtonsPanelGeometry g = HudButtonsPanelGeometryFor(HudButtonsPanelOptions());
    CHECK(g.previousTick.x0 >= g.replayBack[0].x1 + 4.f);
    CHECK(g.replayForward[0].x0 >= g.nextTick.x1 + 4.f);
    CHECK(g.tickLabel.x0 >= g.previousTick.x1);
    CHECK(g.nextTick.x0 >= g.tickLabel.x1);
    CHECK(g.nextTick.x1 < g.width);
    float middleY = (g.previousTick.y0 + g.previousTick.y1) * 0.5f;
    CHECK(HudButtonsPanelControlAt(g, (g.previousTick.x0 + g.previousTick.x1) * 0.5f, middleY) ==
          HudControl::PreviousTick);
    CHECK(HudButtonsPanelControlAt(g, (g.nextTick.x0 + g.nextTick.x1) * 0.5f, middleY) == HudControl::NextTick);
    CHECK(HudButtonsPanelControlAt(g, (g.tickLabel.x0 + g.tickLabel.x1) * 0.5f, middleY) == HudControl::None);
    CHECK(std::string(HudControlName(HudControl::PreviousTick)) == "previous_tick");
    CHECK(std::string(HudControlName(HudControl::NextTick)) == "next_tick");
    CHECK(std::string(HudControlName(HudControl::PreviousStep)) == "previous_step");
    CHECK(std::string(HudControlName(HudControl::NextStep)) == "next_step");
    CHECK(std::string(HudControlName(HudControl::ShotMarker)) == "shot_marker");
}

TEST_CASE("panel layout: the top line has the panel's width, left of the menu's ≡") {
    for (float seconds : {2.f, 5.f, 10.f}) {
        HudPanelOptions options;
        options.graphSeconds = seconds;
        HudPanelGeometry g = HudPanelGeometryFor(options);
        CHECK(g.headerRight < g.menuToggle.x0);
        CHECK(g.headerRight >= 300.f);
    }
    HudHeaderFit fit = HudFitHeader(80.f, 50.f, 92.f);
    CHECK(fit.hasWeapon);
    CHECK(fit.scale == 1.f);
    fit = HudFitHeader(100.f, 60.f, 92.f);
    CHECK(fit.hasWeapon);
    CHECK(fit.scale == doctest::Approx(0.92f));
    fit = HudFitHeader(122.f, 100.f, 92.f);
    CHECK_FALSE(fit.hasWeapon);
    CHECK(fit.scale == doctest::Approx(0.92f));
    fit = HudFitHeader(122.f, 90.f, 92.f);
    CHECK_FALSE(fit.hasWeapon);
    CHECK(fit.scale == 1.f);
    fit = HudFitHeader(110.f, 0.f, 92.f);
    CHECK(fit.hasWeapon);
    CHECK(fit.scale == doctest::Approx(92.f / 110.f));
    CHECK(HudFitHeader(300.f, 250.f, 92.f).scale == kHudHeaderLeast);
    CHECK(HudFitHeader(122.f, 100.f, 330.f).scale == 1.f);
}

namespace {

HudLandingStep LandingFrame(HudLandingTracker& landing, int tick, bool isSeek = false, bool isSkipping = false,
                            bool isPaused = false) {
    return landing.Update(tick, isSeek, isSkipping, isPaused, 1.0);
}

}  // namespace

TEST_CASE("bad shot landing: as in game, through the seek's keyframe to the pause") {
    HudLandingTracker landing;
    landing.Start(130390, 132000);
    CHECK(landing.Landing().seekTick == 130294);
    CHECK(LandingFrame(landing, 132000) == HudLandingStep::None);
    CHECK(LandingFrame(landing, 132001) == HudLandingStep::None);
    CHECK(LandingFrame(landing, 129220, true) == HudLandingStep::None);
    CHECK(LandingFrame(landing, 130295, true) == HudLandingStep::None);
    for (int tick = 130296; tick < 130422; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(LandingFrame(landing, 130422) == HudLandingStep::Pause);
    CHECK_FALSE(landing.IsActive());
}

TEST_CASE("bad shot landing: a jump back from inside its own lead-in waits for the seek") {
    HudLandingTracker landing;
    landing.Start(129769, 129733);
    CHECK(LandingFrame(landing, 129733) == HudLandingStep::None);
    for (int tick = 129734; tick <= 129830; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(landing.IsActive());
    CHECK(LandingFrame(landing, 129673, true) == HudLandingStep::None);
    for (int tick = 129674; tick < 129801; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(LandingFrame(landing, 129801) == HudLandingStep::Pause);
    landing.Start(5000, 5020);
    CHECK(LandingFrame(landing, 5020) == HudLandingStep::None);
    for (int tick = 5021; tick <= 5040; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(LandingFrame(landing, 4904, true) == HudLandingStep::None);
    for (int tick = 4905; tick < 5032; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(LandingFrame(landing, 5032) == HudLandingStep::Pause);
}

TEST_CASE("bad shot landing: a short jump forward, a seek elsewhere, paused or skipping, and the timeout") {
    HudLandingTracker landing;
    landing.Start(1110, 1000);
    CHECK(LandingFrame(landing, 1000) == HudLandingStep::None);
    CHECK(LandingFrame(landing, 1014) == HudLandingStep::None);
    for (int tick = 1015; tick < 1142; tick++) {
        REQUIRE(LandingFrame(landing, tick) == HudLandingStep::None);
    }
    CHECK(LandingFrame(landing, 1142) == HudLandingStep::Pause);
    landing.Start(5000, 9000);
    LandingFrame(landing, 9000);
    LandingFrame(landing, 4904, true);
    LandingFrame(landing, 4910);
    CHECK(LandingFrame(landing, 20000, true) == HudLandingStep::Dropped);
    landing.Start(5000, 9000);
    LandingFrame(landing, 9000);
    CHECK(LandingFrame(landing, 4904, true, true) == HudLandingStep::None);
    CHECK(LandingFrame(landing, 5100, false, false, true) == HudLandingStep::None);
    CHECK(landing.IsActive());
    CHECK(landing.Update(9000, false, false, false, kHudLandingTimeoutSeconds + 1.0) == HudLandingStep::TimedOut);
    CHECK_FALSE(landing.IsActive());
    CHECK(landing.Update(9000, false, false, false, 1.0) == HudLandingStep::None);
}

TEST_CASE("bad shot landing: only the seek has a time limit, not the lead-in, in slow motion or paused") {
    constexpr double kLate = kHudLandingTimeoutSeconds + 60.0;
    HudLandingTracker landing;
    landing.Start(5000, 9000);
    landing.Update(9000, false, false, false, 0.0);
    CHECK(landing.Update(4904, true, false, false, 1.0) == HudLandingStep::None);
    for (int tick = 4905; tick < 5032; tick++) {
        REQUIRE(landing.Update(tick, false, false, false, kLate) == HudLandingStep::None);
    }
    CHECK(landing.Update(5032, false, false, false, kLate) == HudLandingStep::Pause);

    landing.Start(5000, 9000);
    landing.Update(9000, false, false, false, 0.0);
    CHECK(landing.Update(4904, true, false, true, 1.0) == HudLandingStep::None);
    CHECK(landing.Update(4904, false, false, true, kLate) == HudLandingStep::None);
    CHECK(landing.Update(5031, false, false, false, kLate) == HudLandingStep::None);
    CHECK(landing.Update(5032, false, false, false, kLate) == HudLandingStep::Pause);
}

TEST_CASE(
    "shot markers: a press is a click when released near where it went down, though the graph scrolled the shot away") {
    CHECK(HudIsMarkerClick(100.f, 50.f, 100.f, 50.f));
    CHECK(HudIsMarkerClick(100.f, 50.f, 105.f, 53.f));
    CHECK_FALSE(HudIsMarkerClick(100.f, 50.f, 112.f, 50.f));
    CHECK_FALSE(HudIsMarkerClick(100.f, 50.f, 100.f, 30.f));
}

TEST_CASE("move keys: what the keys did before a shot") {
    constexpr uint64_t A = 0x200, D = 0x400, W = 0x8;
    uint64_t keys[kHudMoveKeysWindow] = {};
    bool known[kHudMoveKeysWindow];
    for (bool& k : known) {
        k = true;
    }
    auto Kind = [&]() { return HudMoveKeysFor(keys, known, kHudMoveKeysWindow); };
    for (uint64_t& k : keys) {
        k = A;
    }
    CHECK(Kind() == HudMoveKeys::Holding);
    for (int i = kHudMoveKeysWindow - 10; i < kHudMoveKeysWindow; i++) {
        keys[i] = 0;
    }
    CHECK(Kind() == HudMoveKeys::Gliding);
    keys[kHudMoveKeysWindow - 6] = D;
    keys[kHudMoveKeysWindow - 5] = D;
    CHECK(Kind() == HudMoveKeys::CounterStrafing);
    keys[kHudMoveKeysWindow - 1] = D;
    CHECK(Kind() == HudMoveKeys::CounterStrafing);
    for (int i = kHudMoveKeysWindow - kHudCounterStrafeTicks - 1; i < kHudMoveKeysWindow; i++) {
        keys[i] = D;
    }
    CHECK(Kind() == HudMoveKeys::Holding);
    keys[kHudMoveKeysWindow - kHudCounterStrafeTicks - 1] = 0;
    CHECK(Kind() == HudMoveKeys::CounterStrafing);
    for (uint64_t& k : keys) {
        k = W;
    }
    CHECK(Kind() == HudMoveKeys::Holding);
    for (uint64_t& k : keys) {
        k = 0x1;
    }
    CHECK(Kind() == HudMoveKeys::Other);
    known[3] = false;
    CHECK(Kind() == HudMoveKeys::Unknown);
}
