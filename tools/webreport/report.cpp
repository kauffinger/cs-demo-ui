// What the site's report page shows, as JSON, from a history file. No rule lives here: the bursts are the plugin's
// (hud_shot_index), the bad shots in duels the panel's (hud_kills), the counts and lines the launcher's (summary).
#include "report.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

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
