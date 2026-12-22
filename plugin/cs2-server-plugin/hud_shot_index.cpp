#include "hud_shot_index.h"

#include <algorithm>

#include "hud_history_store.h"
#include "hud_input_bits.h"
#include "hud_ticks.h"

HudMoveKeys HudMoveKeysFor(const uint64_t* keys, const bool* known, int count) {
    if (count <= 0) {
        return HudMoveKeys::Unknown;
    }
    for (int i = 0; i < count; i++) {
        if (!known[i]) {
            return HudMoveKeys::Unknown;
        }
    }
    constexpr uint64_t kAxes[2][2] = {{kHudInMoveLeft, kHudInMoveRight}, {kHudInForward, kHudInBack}};
    bool isCounter = false;
    bool isHolding = false;
    bool isGliding = false;
    for (const auto& axis : kAxes) {
        bool hasFirst = false;
        bool hasSecond = false;
        for (int i = 0; i < count; i++) {
            hasFirst = hasFirst || (keys[i] & axis[0]) != 0;
            hasSecond = hasSecond || (keys[i] & axis[1]) != 0;
        }
        uint64_t heldAtShot = keys[count - 1] & (axis[0] | axis[1]);
        int heldTicks = 0;
        for (int i = count - 1; heldAtShot != 0 && i >= 0 && (keys[i] & heldAtShot) == heldAtShot; i--) {
            heldTicks++;
        }
        if (hasFirst && hasSecond && (heldAtShot == 0 || heldTicks <= kHudCounterStrafeTicks)) {
            isCounter = true;
        } else if (heldAtShot != 0) {
            isHolding = true;
        } else if (hasFirst || hasSecond) {
            isGliding = true;
        }
    }
    return isCounter   ? HudMoveKeys::CounterStrafing
           : isHolding ? HudMoveKeys::Holding
           : isGliding ? HudMoveKeys::Gliding
                       : HudMoveKeys::Other;
}

static int RecentSlot(int tick) { return ((tick % kHudMoveKeysWindow) + kHudMoveKeysWindow) % kHudMoveKeysWindow; }

void HudBurstIndexer::FillContext(HudIndexedBurst* burst, int tick) const {
    uint64_t keys[kHudMoveKeysWindow];
    bool known[kHudMoveKeysWindow];
    for (int i = 0; i < kHudMoveKeysWindow; i++) {
        int t = tick - (kHudMoveKeysWindow - 1) + i;
        const Recent& recent = recent_[RecentSlot(t)];
        known[i] = recent.tick == t && recent.hasKeys;
        keys[i] = known[i] ? recent.keys : 0;
    }
    burst->keys = HudMoveKeysFor(keys, known, kHudMoveKeysWindow);
}

void HudBurstIndexer::Restart() {
    tracker_.Clear();
    hasPrevious_ = false;
    pawn_ = -1;
    isLatestOpen_ = false;
}

void HudBurstIndexer::Add(const HudFileRecord& record, int tick, const HudFileShot* shot) {
    // Older recordings can omit velocity or report zero throughout a moving player's match.
    if (record.isInMatch && record.isPresent && record.isAlive) {
        missingShotSpeed_ |= record.shots > 0 && !record.hasVelocity;
        hasMovement_ |= record.hasVelocity && (record.vx != 0.f || record.vy != 0.f);
    }
    if (!record.isPresent || (record.isAlive && !record.hasVelocity)) {
        return;
    }
    if (!record.isAlive && shot != nullptr && shot->isShooterDying && record.shots > 0 && hasPrevious_ &&
        tick == previousTick_ + 1 && (pawn_ == -1 || record.pawnIndex == pawn_)) {
        HudFileRecord dying = record;
        dying.isAlive = true;
        dying.hasVelocity = true;
        dying.vx = previousRecord_.vx;
        dying.vy = previousRecord_.vy;
        dying.isOnGround = previousRecord_.isOnGround;
        dying.isCrouched = previousRecord_.isCrouched;
        AddJudged(dying, tick, shot);
    }
    if (!record.isAlive || (pawn_ != -1 && record.pawnIndex != pawn_) ||
        (hasPrevious_ && tick - previousTick_ > kHudMaxTickJump)) {
        Restart();
    } else if (hasPrevious_ && tick != previousTick_ + 1) {
        tracker_.MarkGap();
    }
    if (!record.isAlive) {
        return;
    }
    AddJudged(record, tick, shot);
}

void HudBurstIndexer::AddJudged(const HudFileRecord& record, int tick, const HudFileShot* shot) {
    pawn_ = record.pawnIndex;
    Recent& recent = recent_[RecentSlot(tick)];
    recent.tick = tick;
    recent.hasKeys = record.hasButtons;
    recent.keys = record.buttons;

    HudShotGame game;
    bool hasGame = shot != nullptr && record.shots > 0;
    if (hasGame) {
        bool isBefore = hasPrevious_ && previousTick_ == tick - 1;
        game = HudJudgeFileShot(*shot, record, isBefore ? &previousRecord_ : nullptr, tickInterval_);
    }
    HudTickRecord made = HudRecordFromFile(record, tick, 0, hasPrevious_ ? &previousLimit_ : nullptr,
                                           hasPrevious_ ? &previousRecovery_ : nullptr, hasGame ? &game : nullptr);
    tracker_.Apply(made.calls[0]);
    previousLimit_ = made.limit;
    previousRecovery_ = made.recovery;
    previousRecord_ = record;
    hasPrevious_ = true;
    previousTick_ = tick;

    const HudBurst& summary = tracker_.LatestBurst();
    if (!summary.hasShot) {
        return;
    }
    bool isNew = !isLatestOpen_ || bursts_.back().tick != summary.tick;
    if (isNew) {
        bursts_.push_back(HudIndexedBurst());
        // The entity update can already show a different item or an empty hand on the death tick.
        bursts_.back().itemDef = hasGame && shot->itemDef != 0 ? shot->itemDef : record.itemDef;
        bursts_.back().isInMatch = record.isInMatch;
        hasMovingShot_ |= record.isInMatch && summary.verdict == HudShotVerdict::Moving;
        FillContext(&bursts_.back(), summary.tick);
        isLatestOpen_ = true;
    }
    static_cast<HudBurst&>(bursts_.back()) = summary;
}

bool HudIndexBursts(const HudHistoryFile& file, int player, std::vector<HudIndexedBurst>* out, bool* reliableSpeeds) {
    out->clear();
    if (!file.IsOpen() || player < 0 || player >= file.PlayerCount()) {
        return false;
    }
    constexpr int kChunkTicks = 8192;
    HudBurstIndexer indexer;
    if (file.TickInterval() > 0.f) {
        indexer.SetTickInterval(file.TickInterval());
    }
    std::vector<HudFileRecord> records;
    for (int from = file.FirstTick(); from <= file.LastTick(); from += kChunkTicks) {
        int to = std::min(from + kChunkTicks - 1, file.LastTick());
        if (!file.Read(player, from, to, &records)) {
            return false;
        }
        for (size_t i = 0; i < records.size(); i++) {
            int tick = from + (int)i;
            const HudFileShot* shot = records[i].shots > 0 ? file.ShotAt(player, tick) : nullptr;
            indexer.Add(records[i], tick, shot);
        }
    }
    *out = indexer.Bursts();
    if (reliableSpeeds != nullptr) {
        *reliableSpeeds = indexer.HasReliableSpeeds();
    }
    return true;
}

int HudPreviousBadShot(const std::vector<int>& demoTicks, int tick, int landed) {
    auto end = landed >= 0 ? std::lower_bound(demoTicks.begin(), demoTicks.end(), landed)
                           : std::upper_bound(demoTicks.begin(), demoTicks.end(), tick);
    return end == demoTicks.begin() ? -1 : *(end - 1);
}

int HudNextBadShot(const std::vector<int>& demoTicks, int tick, int landed) {
    auto next = std::upper_bound(demoTicks.begin(), demoTicks.end(), landed >= 0 ? landed : tick);
    return next == demoTicks.end() ? -1 : *next;
}

int HudBadShotPosition(const std::vector<int>& demoTicks, int tick, int landed) {
    return (int)(std::upper_bound(demoTicks.begin(), demoTicks.end(), landed >= 0 ? landed : tick) - demoTicks.begin());
}

HudLanding HudLandingFor(int shotTick) {
    HudLanding landing;
    landing.seekTick = shotTick - kHudLandLeadTicks > 0 ? shotTick - kHudLandLeadTicks : 0;
    landing.pauseTick = shotTick + kHudLateStopTicks;
    return landing;
}

bool HudKeepsLandedShot(int landedShotTick, int tick, bool isLanding) {
    if (landedShotTick < 0) {
        return false;
    }
    return isLanding || (tick >= landedShotTick - kHudLandLeadTicks - kHudLandSlackTicks &&
                         tick <= landedShotTick + kHudKeepLandedAfterTicks);
}

void HudLandingTracker::Start(int shotTick, int tickOnScreen) {
    Start(HudLandingFor(shotTick), shotTick, tickOnScreen);
}

void HudLandingTracker::Start(const HudLanding& landing, int anchorTick, int tickOnScreen) {
    *this = HudLandingTracker();
    isActive_ = true;
    anchorTick_ = anchorTick;
    landing_ = landing;
    isFresh_ = true;
    needsSeek_ = tickOnScreen > landing_.seekTick;
}

HudLandingStep HudLandingTracker::Update(int tick, bool isSeek, bool isSkipping, bool isPaused,
                                         double secondsSinceStart) {
    if (!isActive_) {
        return HudLandingStep::None;
    }
    if (!hasReachedLeadIn_ && secondsSinceStart > kHudLandingTimeoutSeconds) {
        isActive_ = false;
        return HudLandingStep::TimedOut;
    }
    if (isFresh_) {
        isFresh_ = false;
        return HudLandingStep::None;
    }
    hasSeenSeek_ = hasSeenSeek_ || isSeek;
    if (isSkipping) {
        return HudLandingStep::None;
    }
    if (!hasReachedLeadIn_) {
        if (!needsSeek_ || hasSeenSeek_) {
            hasReachedLeadIn_ = tick >= landing_.seekTick - 8 && tick < landing_.pauseTick;
        }
        return HudLandingStep::None;
    }
    if (isPaused) {
        return HudLandingStep::None;
    }
    if (tick < landing_.seekTick - kHudLandSlackTicks || tick > landing_.pauseTick + kHudLandSlackTicks) {
        isActive_ = false;
        return HudLandingStep::Dropped;
    }
    if (tick >= landing_.pauseTick) {
        isActive_ = false;
        return HudLandingStep::Pause;
    }
    return HudLandingStep::None;
}
