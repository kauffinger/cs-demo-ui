// What the site's report page shows, as JSON, from a history file. No rule lives here: the bursts are the plugin's
// (hud_shot_index), the bad shots in duels the panel's (hud_kills), the counts and lines the launcher's (summary). Only
// the shots' rounds are the report's own, from the kills.
#include "report.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <map>

#include "hud_history_store.h"
#include "hud_input_bits.h"
#include "hud_kills.h"
#include "hud_shot_index.h"
#include "hud_weapon.h"
#include "summary.h"
#include "window_model.h"

namespace {

void Add(std::string* out, const char* format, ...) __attribute__((format(printf, 2, 3)));
void Add(std::string* out, const char* format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    *out += text;
}

void AddString(std::string* out, const std::string& text) {
    *out += '"';
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') {
            *out += '\\';
            *out += (char)c;
        } else if (c < 0x20 || c == 0x7f) {
            Add(out, "\\u%04x", c);
        } else {
            *out += (char)c;
        }
    }
    *out += '"';
}

const char* KeysName(HudMoveKeys keys) {
    switch (keys) {
        case HudMoveKeys::Holding:
            return "holding";
        case HudMoveKeys::Gliding:
            return "gliding";
        case HudMoveKeys::CounterStrafing:
            return "counter_strafing";
        case HudMoveKeys::Other:
            return "other";
        case HudMoveKeys::Unknown:
            break;
    }
    return "unknown";
}

// The ticks around a shot, for the page's graph: the speed, on the ground or not, the movement keys.
void AddGraph(std::string* out, const HudHistoryFile& file, int player, int tick) {
    int from = std::max(file.FirstTick(), tick - kReportGraphTicksBefore);
    int to = std::min(file.LastTick(), tick + kReportGraphTicksAfter);
    std::vector<HudFileRecord> records;
    if (from > to || !file.Read(player, from, to, &records)) {
        *out += "null";
        return;
    }
    Add(out, "{\"from\":%d,\"speed\":[", from);
    for (size_t i = 0; i < records.size(); i++) {
        const HudFileRecord& r = records[i];
        bool hasSpeed = r.isPresent && r.isAlive && r.hasVelocity;
        Add(out, hasSpeed ? "%s%.1f" : "%snull", i > 0 ? "," : "", (double)HudFileSpeed(r));
    }
    *out += "],\"ground\":[";
    for (size_t i = 0; i < records.size(); i++) {
        Add(out, "%s%d", i > 0 ? "," : "", records[i].isOnGround);
    }
    *out += "],\"keys\":[";
    for (size_t i = 0; i < records.size(); i++) {
        const HudFileRecord& r = records[i];
        int keys = !r.hasButtons
                       ? -1
                       : ((r.buttons & kHudInForward) != 0 ? 1 : 0) | ((r.buttons & kHudInMoveLeft) != 0 ? 2 : 0) |
                             ((r.buttons & kHudInBack) != 0 ? 4 : 0) | ((r.buttons & kHudInMoveRight) != 0 ? 8 : 0);
        Add(out, "%s%d", i > 0 ? "," : "", keys);
    }
    *out += "]}";
}

void AddSummary(std::string* out, const DemoSummary& s) {
    Add(out,
        "{\"first_shots\":%d,\"accurate\":%d,\"tagged\":%d,\"too_early\":%d,\"median_too_early_ms\":%d,"
        "\"kept_moving\":%d,\"moving_other\":%d,\"in_air\":%d,\"recovering\":%d,\"at_limit\":%d,\"unknown\":%d,"
        "\"holding\":%d,\"gliding\":%d,\"counter_strafing\":%d,\"median_counter_strafing_ms\":%d}",
        s.firstShots, s.accurate, s.tagged, s.tooEarly, s.medianTooEarlyMs, s.keptMoving, s.movingOther, s.inAir,
        s.recovering, s.atLimit, s.unknown, s.holding, s.gliding, s.counterStrafing, s.medianCounterStrafingMs);
}

// A round as its kills show it. Each kill holds its round's number and the seconds since its freeze time ended.
struct KillRound {
    int start = 0;   // the tick its freeze time ended
    int number = 0;  // 0 when the kills don't prove it
    int lastKill = 0;
    int firstKillAfterPlant = INT32_MAX;
    int lastKillBeforePlant = -1;
    float roundTime = -1.f;
};

// The game counts a round as played when it ends, so a kill after the end carries the next round's number. A round's
// number is proven by kills with both numbers (the lower one), or by a kill that can't come after the end: an enemy
// killed before a plant, with time left.
std::vector<KillRound> KillRounds(const HudHistoryFile& file) {
    struct Kills {
        KillRound round;
        int lowest = INT32_MAX;
        int highest = 0;
        int provenLowest = INT32_MAX;
        int provenHighest = 0;
    };
    float interval = file.TickInterval();
    std::map<int, Kills> byStart;
    for (const HudFileKill& kill : file.Kills()) {
        if ((kill.flags & kHudKillInMatch) == 0 || kill.round <= 0 || !(kill.roundSeconds >= 0.f) ||
            !(interval > 0.f)) {
            continue;
        }
        int start = kill.tick - (int)std::lround(kill.roundSeconds / interval);
        Kills& k = byStart[start];
        k.round.start = start;
        k.round.lastKill = std::max(k.round.lastKill, kill.tick);
        if ((kill.flags & kHudKillAfterPlant) != 0) {
            k.round.firstKillAfterPlant = std::min(k.round.firstKillAfterPlant, kill.tick);
        } else {
            k.round.lastKillBeforePlant = std::max(k.round.lastKillBeforePlant, kill.tick);
        }
        if (kill.roundTimeSeconds > 0.f) {
            k.round.roundTime = kill.roundTimeSeconds;
        }
        k.lowest = std::min(k.lowest, kill.round);
        k.highest = std::max(k.highest, kill.round);
        bool isBeforeEnd = kill.killer >= 0 && kill.killer != kill.victim &&
                           (kill.flags & (kHudKillTeamKill | kHudKillAfterPlant)) == 0 && kill.roundTimeSeconds > 0.f &&
                           kill.roundSeconds < kill.roundTimeSeconds;
        if (isBeforeEnd) {
            k.provenLowest = std::min(k.provenLowest, kill.round);
            k.provenHighest = std::max(k.provenHighest, kill.round);
        }
    }
    std::vector<KillRound> rounds;
    for (auto& [start, k] : byStart) {
        bool isProven = k.provenHighest > 0;
        bool isConsistent =
            k.highest - k.lowest <= 1 && (!isProven || (k.provenLowest == k.lowest && k.provenHighest == k.lowest));
        if (isConsistent && (isProven || k.highest == k.lowest + 1)) {
            k.round.number = k.lowest;
        }
        rounds.push_back(k.round);
    }
    return rounds;
}

// A shot's round: the one whose freeze time ended last before it, when a kill of that round came after the shot or
// the next round is the next number. The clock as the game shows it, when the kills prove whether the bomb was
// planted.
struct ShotRound {
    int number = 0;
    char clock[16] = "";
};

ShotRound ShotRoundAt(const std::vector<KillRound>& rounds, int tick, float interval) {
    ShotRound out;
    auto next = std::upper_bound(rounds.begin(), rounds.end(), tick,
                                 [](int t, const KillRound& round) { return t < round.start; });
    if (next == rounds.begin()) {
        return out;
    }
    const KillRound& round = *(next - 1);
    bool isInside = tick <= round.lastKill || (next != rounds.end() && next->number == round.number + 1);
    if (round.number == 0 || !isInside) {
        return out;
    }
    out.number = round.number;
    if (tick >= round.firstKillAfterPlant) {
        HudFileKill planted;
        planted.flags = kHudKillAfterPlant;
        HudFormatRoundClock(planted, out.clock, sizeof(out.clock));
    } else if (tick <= round.lastKillBeforePlant) {
        HudFileKill at;
        at.roundSeconds = (float)(tick - round.start) * interval;
        at.roundTimeSeconds = round.roundTime;
        HudFormatRoundClock(at, out.clock, sizeof(out.clock));
    }
    return out;
}

}  // namespace

std::string ReportDemoJson(const HudHistoryFile& file) {
    std::string out;
    Add(&out, "{\"version\":%u,\"map\":", file.Version());
    AddString(&out, file.MapName());
    Add(&out, ",\"first_tick\":%d,\"last_tick\":%d,\"tick_interval\":%.9g,\"shot_records\":%s,\"players\":[",
        file.FirstTick(), file.LastTick(), (double)file.TickInterval(), file.HasShotTable() ? "true" : "false");
    int most = -1;
    int mostShots = 0;
    std::vector<HudIndexedBurst> bursts;
    for (int player = 0; player < file.PlayerCount(); player++) {
        int firstShots = -1;
        if (HudIndexBursts(file, player, &bursts)) {
            firstShots = SummarizeBursts(bursts, file.TickInterval()).firstShots;
        }
        if (firstShots > mostShots) {
            most = player;
            mostShots = firstShots;
        }
        Add(&out, "%s{\"steamid\":\"%llu\",\"controller\":%d,\"name\":", player > 0 ? "," : "",
            (unsigned long long)file.PlayerSteamId(player), file.PlayerControllerIndex(player));
        AddString(&out, file.PlayerName(player));
        Add(&out, ",\"first_shots\":%d}", firstShots);
    }
    Add(&out, "],\"most_first_shots\":%d}", most);
    return out;
}

std::string ReportPlayerJson(const HudHistoryFile& file, int player) {
    std::vector<HudIndexedBurst> bursts;
    if (!HudIndexBursts(file, player, &bursts)) {
        return "null";
    }
    float interval = file.TickInterval();
    DemoSummary summary = SummarizeBursts(bursts, interval);
    std::vector<int> duel = HudDuelBadShotTicks(bursts, file.Kills(), player, interval);
    const std::string& name = file.PlayerName(player);
    std::vector<KillRound> rounds = KillRounds(file);

    std::string out = "{\"summary\":";
    AddSummary(&out, summary);
    Add(&out, ",\"percent\":%d", ScorePercent(summary.accurate, summary.firstShots));
    out += ",\"lines\":[";
    std::vector<std::string> lines = FormatSummary(summary, name);
    for (size_t i = 0; i < lines.size(); i++) {
        out += i > 0 ? "," : "";
        AddString(&out, lines[i]);
    }
    out += "],\"breakdown\":";
    AddString(&out, SummaryBreakdown(summary));
    out += ",\"practise\":";
    AddString(&out, PractiseLine(summary, name));
    out += ",\"shots\":[";
    bool isFirst = true;
    for (const HudIndexedBurst& b : bursts) {
        bool isBad = HudIsBadShot(b.verdict);
        const HudWeapon* weapon = FindHudWeapon(b.itemDef);
        char timing[64];
        HudFormatShotTiming(b, interval, timing, sizeof(timing));
        Add(&out, "%s{\"tick\":%d,\"item_def\":%u,\"weapon\":", isFirst ? "" : ",", b.tick, (unsigned)b.itemDef);
        AddString(&out, weapon != nullptr ? weapon->className : "");
        ShotRound round = b.isInMatch ? ShotRoundAt(rounds, b.tick, interval) : ShotRound{};
        Add(&out, ",\"round\":%d,\"round_clock\":\"%s\"", round.number, round.clock);
        Add(&out,
            ",\"in_match\":%d,\"verdict\":\"%s\",\"source\":\"%s\",\"cause\":\"%s\",\"cause_ticks\":%d,\"shots\":%d,"
            "\"punched\":%d,\"punch_deg\":\"%.4f\",\"accurate_before\":%d,\"until_accurate\":%d,",
            b.isInMatch, HudShotVerdictName(b.verdict), HudVerdictSourceName(b.isFromRecord),
            HudFreshCauseName(b.freshCause), b.freshTicks, b.burstShots, b.isPunched, (double)b.punchDegrees,
            b.ticksAccurateBefore, b.ticksUntilAccurate);
        if (b.hasPunchTimes) {
            Add(&out, "\"punch_ms\":[\"%.2f\",\"%.2f\",\"%.2f\"],", b.punchShotTicks * kHudPunchTickMs,
                HudPunchCleanInMs(b), b.punchGoneTicks * kHudPunchTickMs);
        }
        Add(&out, "\"in_duel\":%d,\"bad\":%d,\"keys\":\"%s\",\"speed\":%.1f,\"line\":%.1f,\"timing\":",
            std::binary_search(duel.begin(), duel.end(), b.tick) ? 1 : 0, isBad ? 1 : 0, KeysName(b.keys),
            (double)b.speed, (double)b.threshold);
        AddString(&out, timing);
        if (isBad && b.isInMatch) {
            out += ",\"graph\":";
            AddGraph(&out, file, player, b.tick);
        }
        out += "}";
        isFirst = false;
    }
    out += "]}";
    return out;
}

std::string ReportJson(const HudHistoryFile& file) {
    std::string out = "{\"demo\":" + ReportDemoJson(file) + ",\"players\":[";
    for (int player = 0; player < file.PlayerCount(); player++) {
        out += (player > 0 ? ",\n" : "\n") + ReportPlayerJson(file, player);
    }
    return out + "\n]}\n";
}
