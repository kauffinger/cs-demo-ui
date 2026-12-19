#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <string>

#include "hud_history_file.h"
#include "hud_history_store.h"
#include "hud_hits.h"
#include "hud_shots.h"
#include "hud_speed_history.h"

TEST_CASE("Hits: a drop of the velocity modifier is a hit, recovery isn't") {
    HudHitDetector detector;
    CHECK_FALSE(detector.Update(69986, 7, true, true, 1.f));
    CHECK_FALSE(detector.Update(69987, 7, true, true, 1.f));
    CHECK(detector.Update(69988, 7, true, true, 0.296712f));
    CHECK_FALSE(detector.Update(69989, 7, true, true, 0.302962f));
    CHECK_FALSE(detector.Update(69994, 7, true, true, 0.334211f));
    CHECK(detector.Update(69995, 7, true, true, 0.242132f));
    CHECK_FALSE(detector.Update(69996, 7, true, true, 0.248382f));
    CHECK_FALSE(detector.Update(69997, 7, true, true, 0.247882f));
}

TEST_CASE("Hits: TrueView's states ahead and back are one hit, on the hit's tick") {
    auto at = [](int state) { return state < 195502 ? 1.f : 0.272096f + 0.00625f * (float)(state - 195502); };
    const int states[][2] = {{195500, 195500}, {195501, 195501}, {195502, 195501}, {195503, 195505}, {195504, 195503},
                             {195505, 195507}, {195506, 195505}, {195507, 195506}, {195508, 195509}, {195509, 195508},
                             {195510, 195511}, {195511, 195510}, {195512, 195511}, {195513, 195512}, {195514, 195516},
                             {195515, 195514}, {195516, 195515}, {195517, 195518}, {195518, 195517}, {195519, 195518},
                             {195520, 195519}, {195521, 195523}, {195522, 195521}, {195523, 195522}, {195524, 195526},
                             {195525, 195524}, {195526, 195525}, {195527, 195528}, {195528, 195527}, {195529, 195531},
                             {195530, 195529}, {195531, 195530}, {195532, 195533}, {195533, 195532}};
    HudHitDetector detector;
    std::string hits;
    for (const auto& s : states) {
        if (detector.Update(s[0], 7, true, true, at(s[1]), s[1])) {
            hits += std::to_string(s[0]) + " ";
        }
    }
    CHECK(hits == "195503 ");
}

namespace {

struct Logged {
    int tick, state, shown;
    float reading, game;
};

template <size_t N>
std::string CheckShown(const Logged (&rows)[N]) {
    HudHitDetector detector;
    std::string marks;
    for (const Logged& row : rows) {
        if (detector.Update(row.tick, 7, true, true, row.reading, row.state)) {
            marks += std::to_string(row.tick) + " ";
        }
        CAPTURE(row.tick);
        CHECK(std::fabs(detector.ModifierAt(row.tick, row.shown) - row.game) < 1e-4f);
    }
    return marks;
}

}  // namespace

TEST_CASE("Hits: the modifier on the tick shown, with readings ahead and back") {
    auto at = [](int state) { return state < 195502 ? 1.f : 0.272096f + 0.00625f * (float)(state - 195502); };
    const int states[][2] = {{195500, 195500}, {195501, 195501}, {195502, 195501}, {195503, 195505}, {195504, 195503},
                             {195505, 195507}, {195506, 195505}, {195507, 195506}, {195508, 195509}, {195509, 195508},
                             {195510, 195511}, {195511, 195510}, {195512, 195511}, {195513, 195512}, {195514, 195516}};
    HudHitDetector detector;
    for (const auto& s : states) {
        detector.Update(s[0], 7, true, true, at(s[1]), s[1]);
        CAPTURE(s[0]);
        CHECK(detector.ModifierAt(s[0], s[0] - 1) == doctest::Approx(at(s[0] - 1)).epsilon(1e-5));
    }

    const Logged faceit[] = {
        {126145, 135911, 135905, 1.0000f, 1.000000f}, {126146, 135912, 135906, 1.0000f, 1.000000f},
        {126147, 135913, 135907, 1.0000f, 1.000000f}, {126148, 135914, 135908, 1.0000f, 1.000000f},
        {126149, 135909, 135909, 0.2510f, 0.250956f}, {126150, 135916, 135910, 0.2947f, 0.257206f},
        {126151, 135917, 135911, 0.3010f, 0.263456f}, {126152, 135912, 135912, 0.3072f, 0.269706f},
        {126153, 135913, 135913, 0.2760f, 0.275956f}, {126154, 135920, 135914, 0.2885f, 0.250956f},
        {126155, 135921, 135915, 0.2947f, 0.257206f}, {126156, 135922, 135916, 0.3010f, 0.263456f},
        {126157, 135923, 135917, 0.3072f, 0.269706f}, {126158, 135924, 135918, 0.3135f, 0.275956f},
        {126159, 135925, 135919, 0.3197f, 0.282206f}, {126160, 135920, 135920, 0.2885f, 0.288456f},
        {126161, 135927, 135921, 0.3322f, 0.294706f}, {126162, 135928, 135922, 0.3385f, 0.300956f},
        {126163, 135929, 135923, 0.2885f, 0.250956f}, {126164, 135930, 135924, 0.2947f, 0.257206f},
        {126165, 135925, 135925, 0.2635f, 0.263456f}, {126166, 135932, 135926, 0.3072f, 0.269706f},
        {126167, 135933, 135927, 0.3135f, 0.275956f}, {126168, 135934, 135928, 0.3197f, 0.282206f},
    };
    CHECK(CheckShown(faceit) == "126149 126154 126163 ");

    const Logged nuke[] = {
        {84172, 129966, 129966, 0.9217f, 0.921713f}, {84173, 129969, 129967, 0.9405f, 0.927963f},
        {84174, 129968, 129968, 0.9467f, 0.934213f}, {84175, 129969, 129969, 0.9530f, 0.940463f},
        {84176, 129970, 129970, 0.9592f, 0.946713f}, {84177, 129971, 129971, 0.9655f, 0.952963f},
        {84178, 129972, 129972, 0.9717f, 0.959213f}, {84179, 129973, 129973, 0.9780f, 0.965463f},
        {84180, 129974, 129974, 0.9842f, 0.971713f}, {84181, 129978, 129975, 0.9967f, 0.977963f},
        {84182, 129979, 129976, 1.0000f, 0.984213f}, {84183, 129980, 129977, 1.0000f, 0.990463f},
        {84184, 129981, 129978, 1.0000f, 0.996713f}, {84185, 129982, 129979, 1.0000f, 1.000000f},
        {84186, 129980, 129980, 1.0000f, 1.000000f},
    };
    CHECK(CheckShown(nuke).empty());

    const Logged ancient[] = {
        {195676, 262534, 262534, 1.0000f, 1.000000f}, {195677, 262537, 262535, 1.0000f, 1.000000f},
        {195678, 262536, 262536, 0.2862f, 0.286250f}, {195679, 262537, 262537, 0.2925f, 0.292500f},
        {195680, 262540, 262538, 0.3112f, 0.298750f}, {195681, 262539, 262539, 0.3050f, 0.305000f},
        {195682, 262540, 262540, 0.2862f, 0.286250f}, {195683, 262543, 262541, 0.3042f, 0.292500f},
        {195684, 262542, 262542, 0.2987f, 0.298750f}, {195685, 262546, 262543, 0.3042f, 0.304219f},
        {195686, 262544, 262544, 0.3042f, 0.304219f}, {195687, 262545, 262545, 0.2182f, 0.218235f},
        {195688, 262546, 262546, 0.2182f, 0.218235f}, {195689, 262549, 262547, 0.2182f, 0.218235f},
        {195690, 262548, 262548, 0.2182f, 0.218235f}, {195691, 262551, 262549, 0.2182f, 0.218235f},
        {195692, 262550, 262550, 0.2182f, 0.218235f},
    };
    CHECK(CheckShown(ancient) == "195678 195682 195687 ");

    HudHitDetector ahead;
    for (const Logged& row : faceit) {
        ahead.Update(row.tick, 7, true, true, row.reading, row.state);
    }
    CHECK(ahead.ModifierAt(0, 136200) == 1.f);

    HudHitDetector demoTicks;
    demoTicks.Update(100, 7, true, true, 1.f);
    demoTicks.Update(101, 7, true, true, 0.3f);
    CHECK(demoTicks.ModifierAt(103, -1) == doctest::Approx(0.3125f));
    CHECK(ahead.ModifierAt(126200, -1) == 1.f);
    HudHitDetector none;
    CHECK(none.ModifierAt(100, 100) == 1.f);
    none.Update(100, 7, true, false, 0.f, 100);
    CHECK(none.ModifierAt(100, 100) == 1.f);
}

TEST_CASE("Hits: a state ahead that has recovered doesn't make the tick shown a hit") {
    struct Frame {
        int tick, state;
        float reading;
    };
    const Frame frames[] = {
        {9105, 11105, 0.969707f}, {9105, 11105, 0.988457f}, {9105, 11109, 0.994707f}, {9106, 11106, 0.975957f},
        {9106, 11106, 0.994707f}, {9106, 11110, 1.f},       {9107, 11107, 0.982207f}, {9107, 11107, 1.f},
        {9107, 11111, 1.f},       {9108, 11108, 0.988457f}, {9108, 11108, 1.f},       {9108, 11112, 1.f},
        {9109, 11109, 0.994707f}, {9109, 11109, 1.f},       {9109, 11113, 1.f},       {9110, 11110, 1.f},
        {9110, 11114, 1.f},
    };
    HudHitDetector detector;
    for (const Frame& frame : frames) {
        CAPTURE(frame.tick);
        CHECK_FALSE(detector.Update(frame.tick, 7, true, true, frame.reading, frame.state));
    }
    CHECK_FALSE(detector.Update(9111, 7, true, true, 1.f, 11115));
    CHECK(detector.Update(9112, 7, true, true, 0.9f, 11112));
}

TEST_CASE("Hits: a later frame's newer modifier on an older state tick doesn't make the next reading a hit") {
    // In the air the modifier holds, while the state ahead has landed and recovers.
    struct Frame {
        int tick, state;
        float reading;
    };
    const Frame frames[] = {
        {102431, 104577, 0.631124f}, {102432, 104578, 0.631124f}, {102432, 104578, 0.637374f},
        {102433, 104579, 0.631124f}, {102433, 104579, 0.643624f}, {102434, 104580, 0.631124f},
        {102434, 104580, 0.649874f}, {102435, 104581, 0.637374f}, {102435, 104581, 0.656124f},
    };
    HudHitDetector detector;
    detector.Update(102429, 7, true, true, 1.f, 104575);
    CHECK(detector.Update(102430, 7, true, true, 0.631124f, 104576));
    for (const Frame& frame : frames) {
        CAPTURE(frame.tick);
        CHECK_FALSE(detector.Update(frame.tick, 7, true, true, frame.reading, frame.state));
    }
}

TEST_CASE("Hits: a modifier holding still after a hit isn't hit again, a lower one is") {
    HudHitDetector detector;
    CHECK_FALSE(detector.Update(100983, 7, true, true, 1.f, 100983));
    CHECK(detector.Update(100984, 7, true, true, 0.235882f, 100984));
    for (int tick = 100985; tick <= 100989; tick++) {
        CHECK_FALSE(detector.Update(tick, 7, true, true, 0.235882f, tick));
    }
    CHECK_FALSE(detector.Update(100990, 7, true, true, 0.242132f, 100990));
    CHECK_FALSE(detector.Update(100991, 7, true, true, 0.248382f, 100991));
    CHECK(detector.Update(100992, 7, true, true, 0.2f, 100992));
}

TEST_CASE("Hits: a hit seen on a later frame of a tick goes on the next tick") {
    HudHitDetector detector;
    CHECK_FALSE(detector.Update(100, 7, true, true, 1.f, 100));
    CHECK_FALSE(detector.Update(101, 7, true, true, 1.f, 101));
    CHECK_FALSE(detector.Update(101, 7, true, true, 0.3f, 102));
    CHECK(detector.Update(102, 7, true, true, 0.30625f, 103));
    CHECK_FALSE(detector.Update(103, 7, true, true, 0.3125f, 104));
}

TEST_CASE("Hits: a tick read again keeps its first answer") {
    HudHitDetector detector;
    detector.Update(100, 7, true, true, 1.f);
    CHECK(detector.Update(101, 7, true, true, 0.3f));
    CHECK(detector.Update(101, 7, true, true, 0.30625f));
    CHECK_FALSE(detector.Update(102, 7, true, true, 0.3125f));
    CHECK_FALSE(detector.Update(102, 7, true, true, 0.1f));
}

TEST_CASE("Hits: another pawn, a death, a seek or no reading start over without a hit") {
    HudHitDetector detector;
    detector.Update(100, 7, true, true, 1.f);
    CHECK_FALSE(detector.Update(101, 8, true, true, 0.3f));
    CHECK_FALSE(detector.Update(102, 8, false, true, 0.2f));
    CHECK_FALSE(detector.Update(103, 8, true, true, 0.1f));
    CHECK_FALSE(detector.Update(90, 8, true, true, 0.05f));
    CHECK_FALSE(detector.Update(200, 8, true, true, 0.01f));
    CHECK_FALSE(detector.Update(201, 8, true, false, 0.f));
    CHECK_FALSE(detector.Update(202, 8, true, true, 0.005f));
    CHECK_FALSE(detector.Update(203, 8, true, true, 0.0045f));
    CHECK(detector.Update(204, 8, true, true, 0.f));
    detector.Reset();
    CHECK_FALSE(detector.Update(205, 8, true, true, 0.f));
}

namespace {

void Run(HudShotTracker& tracker, int from, int to, float speed = 200.f) {
    for (int tick = from; tick <= to; tick++) {
        tracker.Update(tick, speed, 73.1f, true, 1, 0, {true, 73.1f});
    }
}

}  // namespace

TEST_CASE("Tracker: an accurate stretch that starts on a hit's tick is the hit's stop") {
    HudShotTracker tracker;
    Run(tracker, 100, 110);
    tracker.Update(111, 60.f, 73.1f, true, 1, 0, {true, 73.1f}, true);
    Run(tracker, 112, 124, 40.f);
    tracker.Update(125, 40.f, 73.1f, true, 1, 1, {true, 73.1f});
    const HudBurst& shot = tracker.LatestBurst();
    CHECK(shot.verdict == HudShotVerdict::Accurate);
    CHECK(shot.ticksAccurateBefore == 14);
    CHECK(shot.isStopFromHit);
    char text[48];
    HudFormatShotTiming(shot, 1.f / 64.f, text, sizeof(text));
    CHECK(std::string(text) == "tagged 219 ms before");
}

TEST_CASE("Tracker: a stop of the player's own isn't tagged, nor one a tick after a hit") {
    SUBCASE("no hit") {
        HudShotTracker tracker;
        Run(tracker, 100, 110);
        Run(tracker, 111, 124, 40.f);
        tracker.Update(125, 40.f, 73.1f, true, 1, 1, {true, 73.1f});
        CHECK_FALSE(tracker.LatestBurst().isStopFromHit);
    }
    SUBCASE("the hit cut the speed to over the limit; the player stopped the rest") {
        HudShotTracker tracker;
        Run(tracker, 100, 110);
        tracker.Update(111, 100.f, 73.1f, true, 1, 0, {true, 73.1f}, true);
        Run(tracker, 112, 124, 40.f);
        tracker.Update(125, 40.f, 73.1f, true, 1, 1, {true, 73.1f});
        CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Accurate);
        CHECK(tracker.LatestBurst().ticksAccurateBefore == 13);
        CHECK_FALSE(tracker.LatestBurst().isStopFromHit);
    }
    SUBCASE("hit while already accurate") {
        HudShotTracker tracker;
        Run(tracker, 100, 105);
        Run(tracker, 106, 110, 20.f);
        tracker.Update(111, 10.f, 73.1f, true, 1, 0, {true, 73.1f}, true);
        tracker.Update(112, 10.f, 73.1f, true, 1, 1, {true, 73.1f});
        CHECK(tracker.LatestBurst().ticksAccurateBefore == 6);
        CHECK_FALSE(tracker.LatestBurst().isStopFromHit);
    }
    SUBCASE("the stretch's start unknown: no claim either way") {
        HudShotTracker tracker;
        tracker.Update(111, 60.f, 73.1f, true, 1, 0, {true, 73.1f}, true);
        tracker.Update(112, 60.f, 73.1f, true, 1, 1, {true, 73.1f});
        CHECK(tracker.LatestBurst().ticksAccurateBefore == -1);
        CHECK_FALSE(tracker.LatestBurst().isStopFromHit);
    }
}

TEST_CASE("Tracker: a hit stop's text at every length") {
    HudBurst shot;
    shot.hasShot = true;
    shot.verdict = HudShotVerdict::Accurate;
    shot.isStopFromHit = true;
    char text[48];
    shot.ticksAccurateBefore = 0;
    HudFormatShotTiming(shot, 1.f / 64.f, text, sizeof(text));
    CHECK(std::string(text) == "tagged just before");
    shot.ticksAccurateBefore = 3;
    HudFormatShotTiming(shot, 1.f / 64.f, text, sizeof(text));
    CHECK(std::string(text) == "tagged 47 ms before");
    shot.ticksAccurateBefore = 96;
    HudFormatShotTiming(shot, 1.f / 64.f, text, sizeof(text));
    CHECK(std::string(text) == "tagged 1.5 s before");
    shot.isStopFromHit = false;
    HudFormatShotTiming(shot, 1.f / 64.f, text, sizeof(text));
    CHECK(std::string(text) == "stopped 1.5 s before");
}

TEST_CASE("Graph: a hit tick keeps its mark; a later frame of the tick doesn't change it") {
    HudSpeedHistory history;
    history.Push(100, 200.f, 215.f, true);
    history.Push(101, 60.f, 215.f, true, 0, false, 1, HudSpeedAccuracy::Accurate, true);
    history.Push(101, 61.f, 215.f, true, 0, false, 1, HudSpeedAccuracy::Accurate, false);
    history.PushUndrawn(102, 0, false);
    REQUIRE(history.At(101) != nullptr);
    CHECK(history.At(101)->isHit);
    CHECK_FALSE(history.At(100)->isHit);
    CHECK_FALSE(history.At(102)->isHit);
}

TEST_CASE("History: the file's hit goes to the graph and the tracker, and a replay gives the same shot row") {
    HudFileRecord file;
    file.isPresent = true;
    file.isAlive = true;
    file.hasVelocity = true;
    file.vx = 60.f;
    file.itemDef = 7;
    file.pawnIndex = 104;
    file.isOnGround = 1;
    file.isScoped = 0;
    file.weaponMode = 0;
    file.hasModifier = true;
    file.isHit = true;
    HudTickRecord record = HudRecordFromFile(file, 111, 1, nullptr);
    CHECK(record.sample.isHit);
    REQUIRE(record.callCount == 1);
    CHECK(record.calls[0].isHit);

    HudShotTracker live;
    HudShotTracker replayed;
    HudSpeedHistory history;
    for (int tick = 100; tick <= 125; tick++) {
        HudTrackerCall call;
        call.kind = HudTrackerCallKind::Update;
        call.tick = tick;
        call.speed = tick < 111 ? 200.f : 60.f;
        call.threshold = 73.1f;
        call.hasThreshold = true;
        call.isOnGround = 1;
        call.shots = tick == 125 ? 1 : 0;
        call.shotLimit = {true, 73.1f};
        call.isHit = tick == 111;
        live.Update(call.tick, call.speed, call.threshold, true, 1, call.shots, call.shotLimit, call.isHit);
        HudTickRecord kept;
        kept.tick = tick;
        HudRecordCall(&kept, call);
        HudReplayRecord(kept, &history, &replayed);
    }
    CHECK(live.LatestBurst().isStopFromHit);
    CHECK(replayed.LatestBurst().isStopFromHit);
    CHECK(replayed.LatestBurst().ticksAccurateBefore == live.LatestBurst().ticksAccurateBefore);
}
