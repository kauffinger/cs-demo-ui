#include "hud_kills.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "hud_shots.h"
#include "hud_ticks.h"
#include "hud_weapon.h"

static int Ticks(float seconds, float tickInterval) {
    return (int)std::lround(seconds / HudTickIntervalOrDefault(tickInterval));
}

int HudFightStartTick(const std::vector<int>& shotTicks, int killTick, float tickInterval) {
    auto it = std::upper_bound(shotTicks.begin(), shotTicks.end(), killTick);
    if (it == shotTicks.begin()) {
        return -1;
    }
    --it;
    if (killTick - *it > Ticks(kHudFightLastShotSeconds, tickInterval)) {
        return -1;
    }
    int gap = Ticks(kHudFightGapSeconds, tickInterval);
    int earliest = killTick - Ticks(kHudFightMaxSeconds, tickInterval);
    int start = *it;
    while (it != shotTicks.begin()) {
        auto before = std::prev(it);
        if (start - *before > gap || *before < earliest) {
            break;
        }
        start = *before;
        it = before;
    }
    return start;
}

HudLanding HudKillLandingFor(int fightStartTick, int killTick, float tickInterval) {
    HudLanding landing;
    int seek = fightStartTick >= 0 ? fightStartTick - Ticks(kHudKillLeadSeconds, tickInterval)
                                   : killTick - Ticks(kHudKillNoShotLeadSeconds, tickInterval);
    landing.seekTick = seek > 0 ? seek : 0;
    landing.pauseTick = killTick + Ticks(kHudKillAfterSeconds, tickInterval);
    return landing;
}

HudLanding HudLandingBefore(int killTick, float leadSeconds, float tickInterval) {
    HudLanding landing;
    int seek = killTick - Ticks(leadSeconds, tickInterval);
    landing.seekTick = seek > 0 ? seek : 0;
    landing.pauseTick = killTick + Ticks(kHudKillAfterSeconds, tickInterval);
    return landing;
}

int HudKillerPovDeath(const std::vector<HudFileKill>& kills, const std::vector<HudKillStop>& stops, int watched,
                      bool isWatchedAlive, int watchedBefore, int fileTick) {
    int player = watched >= 0 && !isWatchedAlive ? watched : watchedBefore != watched ? watchedBefore : -1;
    if (player < 0) {
        return -1;
    }
    const HudFileKill* death = nullptr;
    const HudFileKill* latest = nullptr;
    for (const HudFileKill& kill : kills) {
        if (kill.tick > fileTick) {
            break;
        }
        latest = &kill;
        if (kill.victim == player) {
            death = &kill;
        }
    }
    if (death == nullptr || death->round != latest->round || !HudIsReviewedKill(*death)) {
        return -1;
    }
    for (size_t i = 0; i < stops.size(); i++) {
        if (stops[i].kill.tick == death->tick && stops[i].victim == player) {
            return (int)i;
        }
    }
    return -1;
}

bool HudIsReviewedKill(const HudFileKill& kill) {
    return (kill.flags & kHudKillInMatch) != 0 && kill.killer >= 0 && kill.killer != kill.victim;
}

bool HudIsGunKill(const HudFileKill& kill) {
    const HudWeapon* weapon = kill.itemDef != 0 ? FindHudWeapon(kill.itemDef) : nullptr;
    if (weapon != nullptr) {
        return HudWeaponShowsThreshold(weapon->category);
    }
    if (kill.weapon.empty()) {
        return false;
    }
    for (const char* other : {"Grenade", "Molotov", "Flashbang", "Knife", "World", "C4", "Zeus", "UNKNOWN"}) {
        if (kill.weapon.find(other) != std::string::npos) {
            return false;
        }
    }
    return true;
}

bool HudPlayerShotTicks(const HudHistoryFile& file, std::vector<std::vector<int>>* out) {
    out->assign((size_t)file.PlayerCount(), {});
    if (file.HasShotTable()) {
        for (const HudFileShot& shot : file.Shots()) {
            if (shot.player >= 0 && shot.player < file.PlayerCount()) {
                (*out)[(size_t)shot.player].push_back(shot.tick);
            }
        }
        return true;
    }
    std::vector<HudFileRecord> records;
    for (int player = 0; player < file.PlayerCount(); player++) {
        if (!file.Read(player, file.FirstTick(), file.LastTick(), &records)) {
            return false;
        }
        for (size_t i = 0; i < records.size(); i++) {
            for (int shot = 0; shot < records[i].shots; shot++) {
                (*out)[(size_t)player].push_back(file.FirstTick() + (int)i);
            }
        }
    }
    return true;
}

HudKillShot HudKillShotOf(const HudHistoryFile& file, const HudFileKill& kill,
                          const std::vector<int>& killerShotTicks) {
    HudKillShot shot;
    auto it = std::upper_bound(killerShotTicks.begin(), killerShotTicks.end(), kill.tick);
    if (!HudIsGunKill(kill) || it == killerShotTicks.begin() || kill.tick - *std::prev(it) > kHudKillShotTicks) {
        return shot;
    }
    int tick = *std::prev(it);
    std::vector<HudFileRecord> records;
    if (!file.Read(kill.killer, tick, tick, &records) || records.empty() || !records[0].hasVelocity) {
        return shot;
    }
    const HudFileRecord record = records[0];
    shot.fileTick = tick;
    shot.speed = std::hypot(record.vx, record.vy);

    // A scoped shot can end its own tick unscoped: the game's record says how it was fired, else the tick before does.
    const HudFileShot* fired = file.ShotAt(kill.killer, tick);
    bool hasBefore = file.Read(kill.killer, tick - 1, tick - 1, &records) && !records.empty() && records[0].isAlive &&
                     records[0].itemDef == (fired != nullptr && fired->itemDef != 0 ? fired->itemDef : record.itemDef);
    const HudFileRecord& held = hasBefore ? records[0] : record;
    HudWeaponLimit limit = fired != nullptr && fired->itemDef != 0 && fired->record.mode >= 0
                               ? HudWeaponLimitOf(FindHudWeapon(fired->itemDef), fired->record.mode, -1)
                               : HudWeaponLimitOf(FindHudWeapon(held.itemDef), held.weaponMode, held.isScoped);
    shot.hasThreshold = limit.showsThreshold;
    shot.threshold = limit.threshold;
    return shot;
}

bool HudFileSpeedAt(const HudHistoryFile& file, int player, float tick, float* speed) {
    int before = (int)std::floor(tick);
    float fraction = tick - (float)before;
    std::vector<HudFileRecord> records;
    if (player < 0 || player >= file.PlayerCount() || !file.Read(player, before, before + 1, &records) ||
        records.empty() || !records[0].isAlive || !records[0].hasVelocity) {
        return false;
    }
    float vx = records[0].vx;
    float vy = records[0].vy;
    if (fraction > 0.f && records.size() > 1 && records[1].isAlive && records[1].hasVelocity) {
        vx += (records[1].vx - vx) * fraction;
        vy += (records[1].vy - vy) * fraction;
    }
    *speed = std::hypot(vx, vy);
    return true;
}

std::vector<HudKillStop> HudKillStops(const HudHistoryFile& file, const std::vector<std::vector<int>>& shotTicks) {
    std::vector<HudKillStop> stops;
    for (const HudFileKill& kill : file.Kills()) {
        if (!HudIsReviewedKill(kill)) {
            continue;
        }
        HudKillStop stop;
        stop.kill = kill;
        stop.number = (int)stops.size() + 1;
        stop.killer = kill.killer;
        stop.victim = kill.victim;
        bool hasShots = kill.killer < (int)shotTicks.size();
        stop.fightStartFileTick = HudIsGunKill(kill) && hasShots ? HudFightStartTick(shotTicks[(size_t)kill.killer],
                                                                                     kill.tick, file.TickInterval())
                                                                 : -1;
        stop.landing = HudKillLandingFor(stop.fightStartFileTick, kill.tick, file.TickInterval());
        if (hasShots) {
            stop.shot = HudKillShotOf(file, kill, shotTicks[(size_t)kill.killer]);
        }
        stops.push_back(stop);
    }
    return stops;
}

std::vector<int> HudStepStops(const std::vector<HudKillStop>& stops, HudStepMode mode, int row) {
    std::vector<int> visited;
    for (size_t i = 0; i < stops.size() && row >= 0; i++) {
        bool isKill = stops[i].killer == row;
        bool isDeath = stops[i].victim == row;
        bool isVisited = mode == HudStepMode::Duels    ? isKill || isDeath
                         : mode == HudStepMode::Kills  ? isKill
                         : mode == HudStepMode::Deaths ? isDeath
                                                       : false;
        if (isVisited) {
            visited.push_back((int)i);
        }
    }
    return visited;
}

int HudNextKill(const std::vector<int>& killTicks, int tick, int landed) {
    int count = (int)killTicks.size();
    if (landed >= 0) {
        return landed + 1 < count ? landed + 1 : -1;
    }
    auto it = std::upper_bound(killTicks.begin(), killTicks.end(), tick);
    return it != killTicks.end() ? (int)(it - killTicks.begin()) : -1;
}

int HudPreviousKill(const std::vector<int>& killTicks, int tick, int landed) {
    if (landed >= 0) {
        return landed - 1;
    }
    auto it = std::upper_bound(killTicks.begin(), killTicks.end(), tick);
    return (int)(it - killTicks.begin()) - 1;
}

int HudKillPosition(const std::vector<int>& killTicks, int tick, int landed) {
    if (landed >= 0 && landed < (int)killTicks.size()) {
        return landed + 1;
    }
    return (int)(std::upper_bound(killTicks.begin(), killTicks.end(), tick) - killTicks.begin());
}

bool HudKeepsLandedKill(const HudLanding& landing, int tick, bool isLanding) {
    return isLanding ||
           (tick >= landing.seekTick - kHudLandSlackTicks && tick <= landing.pauseTick + kHudKeepLandedAfterTicks);
}

void HudFormatRoundClock(const HudFileKill& kill, char* out, size_t size) {
    if (size == 0) {
        return;
    }
    out[0] = '\0';
    if ((kill.flags & kHudKillAfterPlant) != 0) {
        snprintf(out, size, "bomb");
        return;
    }
    if (kill.roundSeconds < 0.f || !(kill.roundTimeSeconds > 0.f)) {
        return;
    }
    int left = (int)std::ceil(kill.roundTimeSeconds - kill.roundSeconds - 1e-3f);
    left = left < 0 ? 0 : left;
    snprintf(out, size, "%d:%02d", left / 60, left % 60);
}

std::string HudKillWeaponName(const HudFileKill& kill) { return kill.weapon == "M4A1" ? "M4A1-S" : kill.weapon; }

std::string HudKillNotes(const HudFileKill& kill) {
    std::string notes;
    auto add = [&](uint16_t flag, const char* word) {
        if ((kill.flags & flag) != 0) {
            notes += notes.empty() ? "" : " \xC2\xB7 ";
            notes += word;
        }
    };
    add(kHudKillHeadshot, "HS");
    add(kHudKillWallbang, "wallbang");
    add(kHudKillThroughSmoke, "through smoke");
    add(kHudKillNoScope, "no scope");
    add(kHudKillAttackerBlind, "blind");
    add(kHudKillTeamKill, "team kill");
    return notes;
}

void HudFormatKillLine(const HudFileKill& kill, char* left, size_t leftSize, char* right, size_t rightSize) {
    char clock[16];
    HudFormatRoundClock(kill, clock, sizeof(clock));
    snprintf(left, leftSize, "R%d%s%s", kill.round, clock[0] != '\0' ? " " : "", clock);
    std::string notes = HudKillNotes(kill);
    snprintf(right, rightSize, "%s%s%s", HudKillWeaponName(kill).c_str(), notes.empty() ? "" : " \xC2\xB7 ",
             notes.c_str());
}

bool HudReviewFile(const HudHistoryFile& file, HudFileReview* review, std::string* error) {
    *review = HudFileReview();
    review->bursts.resize((size_t)file.PlayerCount());
    for (int player = 0; player < file.PlayerCount(); player++) {
        if (!HudIndexBursts(file, player, &review->bursts[(size_t)player])) {
            *error = "the history file can't be read";
            return false;
        }
    }
    if (file.HasKillTable()) {
        std::vector<std::vector<int>> shotTicks;
        if (!HudPlayerShotTicks(file, &shotTicks)) {
            *error = "the history file can't be read";
            return false;
        }
        review->killStops = HudKillStops(file, shotTicks);
        review->hasKills = true;
    }
    return true;
}

bool HudIsDuelGun(uint16_t itemDef) {
    const HudWeapon* weapon = FindHudWeapon(itemDef);
    return weapon != nullptr &&
           (weapon->category == HudWeaponCategory::Rifle || strcmp(weapon->className, "weapon_deagle") == 0);
}

std::vector<int> HudDuelBadShotTicks(const std::vector<HudIndexedBurst>& bursts, const std::vector<HudFileKill>& kills,
                                     int player, float tickInterval) {
    std::vector<int> duelEnds;
    for (const HudFileKill& kill : kills) {
        if (HudIsReviewedKill(kill) && (kill.killer == player || kill.victim == player)) {
            duelEnds.push_back(kill.tick);
        }
    }
    std::sort(duelEnds.begin(), duelEnds.end());
    int length = Ticks(kHudDuelSeconds, tickInterval);
    std::vector<int> ticks;
    for (const HudIndexedBurst& burst : bursts) {
        if (!HudIsBadShot(burst.verdict) || !burst.isInMatch || !HudIsDuelGun(burst.itemDef)) {
            continue;
        }
        auto end = std::lower_bound(duelEnds.begin(), duelEnds.end(), burst.tick);
        if (end != duelEnds.end() && *end - burst.tick <= length) {
            ticks.push_back(burst.tick);
        }
    }
    return ticks;
}
