#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "hud_fields.h"
#include "hud_shot_index.h"
#include "player.h"
#include "status.h"
#include "summary.h"
#include "win.h"
#include "window_model.h"

TEST_CASE("launcher status: the plugin's log lines, in any chunks, said once each in plain words") {
    HudLogWatch watch;
    CHECK(watch.Feed("CreateInterface called with Source2ServerConfig001\nFirst hoo").empty());
    std::vector<EventLine> said = watch.Feed("ked frame\r\nHUD fields: all read\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].text == "The HUD is running in CS2.");
    CHECK(said[0].kind == kEventHud);
    CHECK(watch.Feed("First hooked frame\n").empty());

    said = watch.Feed(
        "HUD: bad shots indexed in 312 ms: 216 in the file's 10 players\n"
        "HUD: kills indexed: 177 to step through\n"
        "HUD: follow: player 76561198000000001 is in this demo (slot 3)\n");
    REQUIRE(said.size() == 2);
    CHECK(said[0].text ==
          "\xE2\x97\x81 DUEL \xE2\x96\xB7 above the panel now goes to each kill and death of the player on screen. "
          "The control panel (the button left of \xE2\x89\xA1) steps through their kills, deaths and bad shots too.");
    CHECK(said[0].kind == kEventStep);
    CHECK(said[1].text.find("The followed player is in this demo: the camera stays on them") == 0);
    CHECK(said[1].kind == kEventStep);
}

TEST_CASE("launcher status: what a CS2 update broke, by feature") {
    HudLogWatch watch;
    HudFieldStatus status;
    status.hasScope = false;
    status.hasHits = false;
    char line[96];
    HudFormatFieldsLog(status, line, sizeof(line));
    REQUIRE(std::string(line) == "HUD fields: off: scope, hits");
    std::vector<EventLine> said = watch.Feed(std::string(line) + "\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].text == "The panel can't show scoping, hits: this CS2 needs a newer cs-demo-ui.");
    CHECK(said[0].kind == kEventWarning);

    HudLogWatch players;
    said = players.Feed(
        "Schema: some fields are missing, the overlay can't follow the spectated player\n"
        "HUD fields: off: players\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].text == "The panel stays empty: this CS2 needs a newer cs-demo-ui.");
    CHECK(said[0].kind == kEventWarning);

    HudLogWatch inactive;
    said = inactive.Feed(
        "FrameStageNotify received stage 99, outside -1..63: vtable slot 36 is not FrameStageNotify. "
        "Unhooking, the plugin is inactive for this session.\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].text == "The HUD is off: this CS2 needs a newer cs-demo-ui.");
    CHECK(said[0].kind == kEventWarning);

    HudLogWatch missing;
    said = missing.Feed("HUD: follow: player 76561198000000001 isn't in this demo; the camera is left as it is\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].text == "The followed player isn't in this demo: the camera is left to CS2.");
    CHECK(said[0].kind == kEventWarning);
    said = missing.Feed("HUD: follow: player 76561198000000001 is in this demo (slot 4)\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].text.find("The followed player has joined the demo after all") == 0);
    CHECK(said[0].kind == kEventStep);
    said = missing.Feed("HUD: follow: player 76561198000000001 is in this demo (slot 4)\n");
    CHECK(said.empty());

    HudLogWatch jumped;
    said = jumped.Feed(
        "HUD: follow: player 76561201960265730 (HUD_FOLLOW_PLAYER)\n"
        "HUD: follow: player 76561201960265730 isn't in this demo; the camera is left as it is\n"
        "HUD: follow: now player 76561197960690195: a jump to their kill\n"
        "HUD: follow: player 76561197960690195 is in this demo (slot 8)\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].text == "The followed player isn't in this demo: the camera is left to CS2.");
    said = jumped.Feed("HUD: follow: player 76561201960265730 is in this demo (slot 9)\n");
    REQUIRE(said.size() == 1);
    CHECK(said[0].text.find("The followed player has joined the demo after all") == 0);
}

TEST_CASE("launcher status: the CS2 version against the one the release was checked on") {
    CHECK(Cs2PatchVersion("ClientVersion=2000940\nPatchVersion=1.41.9.5\nProductName=cs2\n") == "1.41.9.5");
    CHECK(Cs2PatchVersion("PatchVersion=1.41.9.5\r\n") == "1.41.9.5");
    CHECK(Cs2PatchVersion("ProductName=cs2\n").empty());
    CHECK(CompareVersions("1.41.9.5", "1.41.9.5") == 0);
    CHECK(CompareVersions("1.41.10.0", "1.41.9.5") == 1);
    CHECK(CompareVersions("1.41.9", "1.41.9.0") == 0);
    CHECK(CompareVersions("1.40.12.1", "1.41.9.5") == -1);
    CHECK(Cs2VersionLine("1.41.9.6", "1.41.9.5") ==
          "CS2 1.41.9.6 is newer than this cs-demo-ui knows (1.41.9.5). If a number on the panel looks wrong, look "
          "for a newer cs-demo-ui.");
    CHECK(Cs2VersionLine("1.41.9.5", "1.41.9.5").empty());
    CHECK(Cs2VersionLine("1.40.1.0", "1.41.9.5").empty());
    CHECK(Cs2VersionLine("", "1.41.9.5").empty());
}

TEST_CASE("launcher status: Windows refused the game the plugin") {
    const wchar_t* logged = L"\\Device\\HarddiskVolume4\\Games\\CS2\\game\\csgo\\cs_demo_ui\\bin\\server.dll";
    CHECK(IsDevicePathOf(logged, L"C:\\Games\\CS2\\game\\csgo\\cs_demo_ui\\bin\\server.dll"));
    CHECK(IsDevicePathOf(logged, L"d:\\games\\cs2\\game\\csgo\\cs_demo_ui\\bin\\SERVER.DLL"));
    CHECK_FALSE(IsDevicePathOf(logged, L"C:\\Games\\CS2\\game\\csgo\\bin\\win64\\server.dll"));
    CHECK_FALSE(IsDevicePathOf(L"C:\\Games\\CS2\\game\\csgo\\cs_demo_ui\\bin\\server.dll",
                               L"C:\\Games\\CS2\\game\\csgo\\cs_demo_ui\\bin\\server.dll"));
    CHECK_FALSE(IsDevicePathOf(logged, L"server.dll"));

    CHECK(PluginBlockedLine("server.dll", "VerifiedAndReputableDesktop", "CS2") ==
          "Error: Windows' Smart App Control blocked the HUD (server.dll) because cs-demo-ui isn't signed yet, so "
          "CS2 was closed. cs-demo-ui can't run while Smart App Control is on.");
    CHECK(PluginBlockedLine("hud-csgo.dll", "Contoso", "CS:GO") ==
          "Error: Windows blocked the HUD (hud-csgo.dll, policy \"Contoso\"), so CS:GO was closed.");

    CHECK(BlockedLoadsSince(FileTimeNow() + 10000000).empty());
}

TEST_CASE("launcher summary: someone else's shots by their name, the account signed in's as yours") {
    DemoSummary s;
    s.firstShots = 45;
    s.accurate = 34;
    s.tooEarly = 6;
    s.medianTooEarlyMs = 16;
    s.keptMoving = 2;
    s.movingOther = 1;
    s.counterStrafing = 5;
    s.medianCounterStrafingMs = 16;
    std::vector<std::string> named = FormatSummary(s, "w0nderful");
    REQUIRE(named.size() == 2);
    CHECK(named[0] == "w0nderful's first shots in this demo (each burst's first, warmup left out):");
    CHECK(PractiseLine(s, "w0nderful") ==
          "One thing to practise: 5 of w0nderful's 9 moving first shots went mid counter-strafe, a median "
          "16 ms too early. Wait a moment longer before firing.");
    std::vector<std::string> yours = FormatSummary(s);
    REQUIRE(yours.size() == 2);
    CHECK(yours[0] == "Your first shots in this demo (each burst's first, warmup left out):");
    CHECK(PractiseLine(s) ==
          "One thing to practise: 5 of your 9 moving first shots went mid counter-strafe, a median 16 ms "
          "too early. Wait a moment longer before you fire.");
    s.counterStrafing = 0;
    s.holding = 4;
    CHECK(PractiseLine(s, "b1t").find("4 of b1t's 9 moving first shots went with a movement key still held. Let go and "
                                      "counter-strafe before shooting.") != std::string::npos);
    s.gliding = 6;
    CHECK(PractiseLine(s, "b1t").find("went while gliding to a stop") != std::string::npos);
    CHECK(SummaryOwner("a\nb\x1b") == "a b 's");
    CHECK(SummaryOwner("") == "your");
}

namespace {

FollowSetting Follow(const std::string& text) {
    FollowSetting setting;
    std::string error;
    REQUIRE(ParseFollow(text, &setting, &error));
    return setting;
}

}  // namespace

TEST_CASE("launcher player: auto, off or a SteamID64, in any case") {
    CHECK(Follow("").mode == FollowMode::Auto);
    CHECK(Follow("Auto").mode == FollowMode::Auto);
    CHECK(Follow("OFF").mode == FollowMode::Off);
    CHECK(Follow("None").mode == FollowMode::Off);
    FollowSetting player = Follow("76561198200982290");
    CHECK(player.mode == FollowMode::Player);
    CHECK(player.steamId == 76561198200982290ULL);
    CHECK(FormatFollow(Follow("Auto")) == "auto");
    CHECK(FormatFollow(Follow("None")) == "off");
    CHECK(FormatFollow(player) == "76561198200982290");

    FollowSetting setting;
    std::string error;
    CHECK_FALSE(ParseFollow("b1t", &setting, &error));
    CHECK(error == "must be auto, off or a SteamID64 (17 digits), not \"b1t\"");
    CHECK_FALSE(ParseFollow("12345", &setting, &error));
    CHECK_FALSE(ParseFollow("00000000000000001", &setting, &error));
}

TEST_CASE("launcher player: the Steam account signed in, one set, or nobody") {
    FollowChoice me = ChooseFollowPlayer(Follow(""), "hud-launcher.ini", 4000000001);
    CHECK(me.steamId == kSteamId64Base + 4000000001);
    CHECK(me.steamId == 76561201960265729ULL);
    CHECK(ChooseFollowPlayer(Follow("AUTO"), "--player", 4000000001).steamId == 76561201960265729ULL);
    CHECK(ChooseFollowPlayer(Follow(""), "hud-launcher.ini", 0).steamId == 0);
    CHECK(ChooseFollowPlayer(Follow("off"), "--player", 4000000001).steamId == 0);
    FollowChoice set = ChooseFollowPlayer(Follow("76561198200982290"), "hud-launcher.ini", 4000000001);
    CHECK(set.steamId == 76561198200982290ULL);
    CHECK(set.how == "player 76561198200982290 (hud-launcher.ini)");
    CHECK(me.isYou);
    CHECK_FALSE(set.isYou);
    FollowChoice mine = ChooseFollowPlayer(Follow("76561201960265729"), "--player", 4000000001);
    CHECK(mine.isYou);
    CHECK(mine.how == "you (76561201960265729, --player)");
    CHECK_FALSE(ChooseFollowPlayer(Follow("76561201960265729"), "--player", 0).isYou);
}

TEST_CASE("launcher player: Steam's account file when ActiveUser reads 0 while signed in") {
    CHECK(SignedInAccount(4000000001, "") == 4000000001);
    CHECK(SignedInAccount(0, "") == 0);
    CHECK(SignedInAccount(0, "\"users\" { broken") == 0);
    CHECK(SignedInAccount(0, "\"users\"\n{\n}\n") == 0);
    CHECK(SignedInAccount(0, "\"users\" { \"not an id\" { \"MostRecent\" \"1\" } }") == 0);

    auto user = [](const char* steamId, const char* fields) {
        return std::string("\t\"") + steamId + "\"\n\t{\n\t\t\"AccountName\"\t\t\"a\"\n" + fields + "\t}\n";
    };
    // As Steam wrote it on 14 Dec 2026: no MostRecent, the timestamp is the sign-in.
    std::string older = user("76561201960265729", "\t\t\"AutoLogin\"\t\t\"1\"\n\t\t\"timestamp\"\t\t\"1797000000\"\n");
    std::string newer = user("76561201960265730", "\t\t\"AutoLogin\"\t\t\"0\"\n\t\t\"timestamp\"\t\t\"1797227825\"\n");
    CHECK(SignedInAccount(0, "\"users\"\n{\n" + older + "}\n") == 4000000001);
    CHECK(SignedInAccount(0, "\"users\"\n{\n" + older + newer + "}\n") == 4000000002);
    CHECK(SignedInAccount(0, "\"users\"\n{\n" + newer + older + "}\n") == 4000000002);
    CHECK(SignedInAccount(4000000001, "\"users\"\n{\n" + newer + "}\n") == 4000000001);
    std::string recent =
        user("76561201960265731", "\t\t\"MostRecent\"\t\t\"1\"\n\t\t\"timestamp\"\t\t\"1700000000\"\n");
    CHECK(SignedInAccount(0, "\"users\"\n{\n" + newer + recent + "}\n") == 4000000003);
}

namespace {

HudIndexedBurst Burst(HudShotVerdict verdict, int until = -1, HudMoveKeys keys = HudMoveKeys::Unknown,
                      bool isInMatch = true) {
    HudIndexedBurst burst;
    burst.verdict = verdict;
    burst.ticksUntilAccurate = until;
    burst.keys = keys;
    burst.isInMatch = isInMatch;
    return burst;
}

}  // namespace

TEST_CASE("launcher summary: the median of an even count is halfway between the middle two") {
    std::vector<HudIndexedBurst> bursts;
    for (int ticks : {40, 2, 5, 1}) {
        bursts.push_back(Burst(HudShotVerdict::Moving, ticks, HudMoveKeys::CounterStrafing));
    }
    DemoSummary s = SummarizeBursts(bursts, 1.f / 64.f);
    CHECK(s.medianTooEarlyMs == 55);
    CHECK(s.medianCounterStrafingMs == 55);
}

TEST_CASE("launcher summary: the panel's verdicts counted, warmup left out, how early as a median") {
    std::vector<HudIndexedBurst> bursts;
    for (int i = 0; i < 6; i++) {
        bursts.push_back(Burst(HudShotVerdict::Accurate));
    }
    bursts.back().isStopFromHit = true;
    bursts.push_back(Burst(HudShotVerdict::Moving, 2, HudMoveKeys::CounterStrafing));
    bursts.push_back(Burst(HudShotVerdict::Moving, 4, HudMoveKeys::CounterStrafing));
    bursts.push_back(Burst(HudShotVerdict::Moving, 6, HudMoveKeys::CounterStrafing));
    bursts.push_back(Burst(HudShotVerdict::Moving, kHudKeptMoving, HudMoveKeys::Holding));
    bursts.push_back(Burst(HudShotVerdict::Moving, kHudTimingPending, HudMoveKeys::Gliding));
    bursts.push_back(Burst(HudShotVerdict::InAir, kHudKeptMoving));
    bursts.push_back(Burst(HudShotVerdict::Borderline, kHudTimingUnknown));
    bursts.push_back(Burst(HudShotVerdict::Recovering, kHudTimingUnknown));
    bursts.push_back(Burst(HudShotVerdict::Moving, 30, HudMoveKeys::Holding, false));

    DemoSummary s = SummarizeBursts(bursts, 1.f / 64.f);
    CHECK(s.firstShots == 14);
    CHECK(s.JudgedShots() == 13);
    CHECK(s.accurate == 6);
    CHECK(s.recovering == 1);
    CHECK(s.unknown == 0);
    CHECK(s.tagged == 1);
    CHECK(s.tooEarly == 3);
    CHECK(s.medianTooEarlyMs == 63);
    CHECK(s.keptMoving == 1);
    CHECK(s.movingOther == 1);
    CHECK(s.inAir == 1);
    CHECK(s.atLimit == 1);
    CHECK(s.counterStrafing == 3);
    CHECK(s.holding == 1);
    CHECK(s.gliding == 1);
    CHECK(s.medianCounterStrafingMs == 63);

    std::vector<std::string> lines = FormatSummary(s);
    REQUIRE(lines.size() == 2);
    CHECK(lines[1] ==
          "  13 first shots: 6 accurate (46%), 1 of them tagged, 3 too early (median 63 ms), 1 kept "
          "moving, 1 in the air, 1 still recovering from a landing, draw or scope, 1 at the limit (excluded), "
          "1 moving with timing unavailable");
    CHECK(SummaryBreakdown(s) ==
          "3 too early (median 63 ms), 1 kept moving, 1 in the air, 1 still recovering from a landing, draw or "
          "scope, 1 at the limit (excluded), 1 moving with timing unavailable");
    CHECK(PractiseLine(s) ==
          "One thing to practise: 3 of your 5 moving first shots went mid counter-strafe, a median 63 "
          "ms too early. Wait a moment longer before you fire.");

    PooledProgress pooled;
    pooled.demos = 5;
    pooled.firstShots = 212;
    pooled.accurate = 123;
    WindowScore score;
    REQUIRE(ParseScore(ScoreText(s, pooled), &score));
    CHECK(score.accurate == 6);
    CHECK(score.firstShots == 13);
    CHECK(score.tagged == 1);
    CHECK(score.pooledAccurate == 123);
    CHECK(score.pooledFirstShots == 212);
    CHECK(score.pooledDemos == 5);
    CHECK(score.owner == "your");
    REQUIRE(ParseScore(ScoreText(s, PooledProgress(), "b1t the 2nd"), &score));
    CHECK(score.owner == "b1t the 2nd's");
    CHECK(score.pooledDemos == 0);
}

TEST_CASE("launcher summary: unjudged shots stay in the CSV but out of scores and pooled progress") {
    DemoSummary none = SummarizeBursts({Burst(HudShotVerdict::Borderline), Burst(HudShotVerdict::Unknown)}, 1.f / 64.f);
    CHECK(none.JudgedShots() == 0);
    CHECK(FormatSummary(none).empty());
    DemoSummary s = none;
    s.firstShots = 55;
    s.accurate = 27;
    CHECK(s.JudgedShots() == 53);
    CHECK(ScorePercent(s.accurate, s.JudgedShots()) == 51);
    std::string csv = ProgressCsvHeader() + ProgressCsvRow("today", "a.dem", "map", 1, s) +
                      ProgressCsvRow("today", "b.dem", "map", 1, none);
    CHECK(csv.find(",55,27,") != std::string::npos);
    PooledProgress pooled = PoolProgress(csv, 1, "c.dem", 1);
    CHECK(pooled.demos == 1);
    CHECK(pooled.firstShots == 53);
    CHECK(pooled.accurate == 27);
}

TEST_CASE("launcher summary: what to practise needs a few shots of one kind") {
    DemoSummary s;
    s.firstShots = 10;
    s.tooEarly = 4;
    s.holding = 2;
    s.gliding = 2;
    CHECK(PractiseLine(s).empty());
    s.holding = 3;
    CHECK(PractiseLine(s).find("3 of your 4 moving first shots went with a movement key still held") !=
          std::string::npos);
    s.gliding = 5;
    s.tooEarly = 8;
    CHECK(PractiseLine(s).find("5 of your 8 moving first shots went while you glided") != std::string::npos);
    CHECK(FormatSummary(DemoSummary()).empty());
}

TEST_CASE("launcher summary: what to practise, on a tie, is holding, then gliding, the simplest fix first") {
    DemoSummary s;
    s.firstShots = 10;
    s.tooEarly = 9;
    s.holding = 3;
    s.gliding = 3;
    s.counterStrafing = 3;
    CHECK(PractiseLine(s).find("went with a movement key still held") != std::string::npos);
    s.holding = 2;
    CHECK(PractiseLine(s).find("went while you glided") != std::string::npos);
}

TEST_CASE("launcher summary: progress.csv's columns as on users' disks, a new one only at the end") {
    CHECK(ProgressCsvHeader() ==
          "date,demo,map,steamid,first_shots,accurate,tagged,too_early,median_too_early_ms,kept_moving,moving_other,"
          "in_air,at_limit,unknown,holding,gliding,counter_strafing,recovering\n");
}

TEST_CASE("launcher summary: progress.csv rows, pooled over the player's last demos") {
    DemoSummary s;
    s.firstShots = 46;
    s.accurate = 31;
    std::string text = ProgressCsvHeader();
    text += ProgressCsvRow("2026-11-01", "faceit1.dem", "de_mirage", 76561201960265729ULL, s);
    s.firstShots = 50;
    s.accurate = 25;
    text += ProgressCsvRow("2026-11-02", "faceit2.dem", "de_inferno", 76561201960265729ULL, s);
    text += ProgressCsvRow("2026-11-02", "pro, demo.dem", "de_nuke", 76561198000000001ULL, s);
    CHECK(text.find("pro  demo.dem") != std::string::npos);

    PooledProgress pooled = PoolProgress(text, 76561201960265729ULL, "faceit3.dem", 5);
    CHECK(pooled.demos == 2);
    CHECK(pooled.firstShots == 96);
    CHECK(pooled.accurate == 56);
    CHECK(PoolProgress(text, 76561201960265729ULL, "faceit2.dem", 5).demos == 1);
    CHECK(PoolProgress(text, 76561201960265729ULL, "faceit3.dem", 1).firstShots == 50);
    CHECK(PoolProgress("", 76561201960265729ULL, "x.dem", 5).demos == 0);
    CHECK(PooledLine(pooled) == "Your last 2 other demos together: 58% accurate of 96 first shots.");
    PooledProgress one;
    one.demos = 1;
    one.firstShots = 45;
    one.accurate = 34;
    CHECK(PooledLine(one, "w0nderful") == "w0nderful's other demo: 76% accurate of 45 first shots.");
    CHECK(PooledLine(PooledProgress()).empty());
}

TEST_CASE("launcher summary: a rerun replaces its row, each demo pools once, the file is kept whole") {
    constexpr uint64_t kMe = 76561201960265729ULL;
    constexpr uint64_t kOther = 76561198000000001ULL;
    DemoSummary s;
    s.firstShots = 40;
    s.accurate = 20;
    std::string text = ProgressCsvWith("", ProgressCsvRow("2026-11-01", "a.dem", "de_nuke", kMe, s), kMe, "a.dem");
    CHECK(text.find(ProgressCsvHeader()) == 0);
    text = ProgressCsvWith(text, ProgressCsvRow("2026-11-01", "a.dem", "de_nuke", kOther, s), kOther, "a.dem");
    s.firstShots = 50;
    text = ProgressCsvWith(text, ProgressCsvRow("2026-11-02", "b.dem", "de_mirage", kMe, s), kMe, "b.dem");
    s.firstShots = 44;
    text = ProgressCsvWith(text, ProgressCsvRow("2026-11-03", "a.dem", "de_nuke", kMe, s), kMe, "a.dem");
    CHECK(text.find("2026-11-01,a.dem,de_nuke,76561201960265729") == std::string::npos);
    CHECK(text.find("2026-11-03,a.dem,de_nuke,76561201960265729,44") != std::string::npos);
    CHECK(text.find("2026-11-01,a.dem,de_nuke,76561198000000001") != std::string::npos);
    PooledProgress pooled = PoolProgress(text, kMe, "c.dem", 5);
    CHECK(pooled.demos == 2);
    CHECK(pooled.firstShots == 94);
    std::string old = ProgressCsvHeader() + ProgressCsvRow("2026-11-01", "a.dem", "m", kMe, s) +
                      ProgressCsvRow("2026-11-02", "a.dem", "m", kMe, s) +
                      ProgressCsvRow("2026-11-03", "b.dem", "m", kMe, s);
    s.firstShots = 10;
    old += ProgressCsvRow("2026-11-04", "a.dem", "m", kMe, s);
    PooledProgress once = PoolProgress(old, kMe, "c.dem", 5);
    CHECK(once.demos == 2);
    CHECK(once.firstShots == 10 + 44);
    std::string comma = ProgressCsvWith("", ProgressCsvRow("2026-11-01", "a,b.dem", "m", kMe, s), kMe, "a,b.dem");
    CHECK(PoolProgress(comma, kMe, "a,b.dem", 5).demos == 0);
    CHECK(ProgressCsvWith(comma, ProgressCsvRow("2026-11-02", "a,b.dem", "m", kMe, s), kMe, "a,b.dem")
              .find("2026-11-01") == std::string::npos);
    std::string byHand = "date,demo\r\n2026-10-30,x.dem,m,76561201960265729,30,15";
    std::string fixed = ProgressCsvWith(byHand, ProgressCsvRow("2026-11-05", "y.dem", "m", kMe, s), kMe, "y.dem");
    CHECK(fixed.find("2026-10-30,x.dem,m,76561201960265729,30,15\n2026-11-05,y.dem") != std::string::npos);
    CHECK(PoolProgress(fixed, kMe, "z.dem", 5).demos == 2);
}

TEST_CASE("launcher summary: progress.csv counts recovering, and a file from before that column still reads") {
    constexpr uint64_t kMe = 76561201960265729ULL;
    DemoSummary s;
    s.firstShots = 40;
    s.accurate = 20;
    s.counterStrafing = 2;
    s.recovering = 3;
    CHECK(ProgressCsvHeader().find(",counter_strafing,recovering\n") != std::string::npos);
    std::string row = ProgressCsvRow("2026-11-06", "b.dem", "m", kMe, s);
    CHECK(row.substr(row.size() - 5) == ",2,3\n");

    const std::string oldRow = "2026-11-01,a.dem,m,76561201960265729,30,15,0,0,-1,0,0,0,0,0,0,0,0\n";
    std::string old =
        "date,demo,map,steamid,first_shots,accurate,tagged,too_early,median_too_early_ms,kept_moving,moving_other,"
        "in_air,at_limit,unknown,holding,gliding,counter_strafing\n" +
        oldRow;
    PooledProgress pooled = PoolProgress(old, kMe, "b.dem", 5);
    CHECK(pooled.demos == 1);
    CHECK(pooled.firstShots == 30);
    CHECK(pooled.accurate == 15);
    std::string updated = ProgressCsvWith(old, row, kMe, "b.dem");
    CHECK(updated == ProgressCsvHeader() + oldRow + row);
    CHECK(PoolProgress(updated, kMe, "c.dem", 5).firstShots == 70);
}
