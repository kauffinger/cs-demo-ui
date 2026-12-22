#pragma once

#include <cstdint>
#include <vector>

#include "hud_history_file.h"
#include "hud_shots.h"

enum class HudMoveKeys : uint8_t {
    Unknown,
    Holding,
    Gliding,
    CounterStrafing,
    Other,
};
constexpr int kHudMoveKeysWindow = 24;
constexpr int kHudCounterStrafeTicks = 8;

HudMoveKeys HudMoveKeysFor(const uint64_t* keys, const bool* known, int count);

struct HudIndexedBurst : HudBurst {
    uint16_t itemDef = 0;
    bool isInMatch = true;
    HudMoveKeys keys = HudMoveKeys::Unknown;
};

inline bool HudIsBadShot(HudShotVerdict verdict) {
    return verdict == HudShotVerdict::Moving || verdict == HudShotVerdict::InAir ||
           verdict == HudShotVerdict::Recovering;
}

class HudBurstIndexer {
   public:
    void Add(const HudFileRecord& record, int tick, const HudFileShot* shot = nullptr);
    const std::vector<HudIndexedBurst>& Bursts() const { return bursts_; }
    bool HasReliableSpeeds() const { return !missingShotSpeed_ && (hasMovement_ || !hasMovingShot_); }
    void SetTickInterval(float tickInterval) {
        tracker_.SetTickInterval(tickInterval);
        tickInterval_ = tickInterval;
    }

   private:
    void Restart();
    void AddJudged(const HudFileRecord& record, int tick, const HudFileShot* shot);

    HudShotTracker tracker_;
    HudShotLimit previousLimit_;
    HudRecoveryInput previousRecovery_;
    HudFileRecord previousRecord_;
    float tickInterval_ = kHudDefaultTickInterval;
    bool hasPrevious_ = false;
    int previousTick_ = 0;
    int pawn_ = -1;
    bool isLatestOpen_ = false;
    bool missingShotSpeed_ = false;
    bool hasMovement_ = false;
    bool hasMovingShot_ = false;
    std::vector<HudIndexedBurst> bursts_;
    struct Recent {
        int tick = -1;
        bool hasKeys = false;
        uint64_t keys = 0;
    };
    Recent recent_[kHudMoveKeysWindow] = {};
    void FillContext(HudIndexedBurst* burst, int tick) const;
};

bool HudIndexBursts(const HudHistoryFile& file, int player, std::vector<HudIndexedBurst>* out,
                    bool* reliableSpeeds = nullptr);

int HudPreviousBadShot(const std::vector<int>& demoTicks, int tick, int landed);
int HudNextBadShot(const std::vector<int>& demoTicks, int tick, int landed);
int HudBadShotPosition(const std::vector<int>& demoTicks, int tick, int landed);

constexpr int kHudLandLeadTicks = 96;
constexpr int kHudLandSlackTicks = 64;
constexpr int kHudKeepLandedAfterTicks = 192;
struct HudLanding {
    int seekTick = 0;
    int pauseTick = 0;
};
HudLanding HudLandingFor(int shotTick);

bool HudKeepsLandedShot(int landedShotTick, int tick, bool isLanding);

enum class HudLandingStep : uint8_t {
    None,
    Pause,
    Dropped,
    TimedOut,
};
// How long the seek may take to reach the lead-in. The lead-in itself takes as long as it takes.
constexpr double kHudLandingTimeoutSeconds = 30.0;

class HudLandingTracker {
   public:
    void Start(int shotTick, int tickOnScreen);
    void Start(const HudLanding& landing, int anchorTick, int tickOnScreen);
    void Stop() { isActive_ = false; }
    bool IsActive() const { return isActive_; }
    const HudLanding& Landing() const { return landing_; }
    int AnchorTick() const { return anchorTick_; }
    HudLandingStep Update(int tick, bool isSeek, bool isSkipping, bool isPaused, double secondsSinceStart);

   private:
    bool isActive_ = false;
    HudLanding landing_;
    int anchorTick_ = -1;
    bool isFresh_ = false;
    bool needsSeek_ = false;
    bool hasSeenSeek_ = false;
    bool hasReachedLeadIn_ = false;
};
