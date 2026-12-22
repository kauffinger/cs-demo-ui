#pragma once

#include <cstdint>

constexpr float kHudSmoothMaxTimeScale = 0.5f;

class HudTickClock {
   public:
    float Update(int tick, bool isPaused, float timeScale, double nowSeconds, float tickInterval);
    float Fraction() const { return fraction_; }

   private:
    bool hasTick_ = false;
    int tick_ = 0;
    double lastNow_ = 0.0;
    double demoSecondsInTick_ = 0.0;
    float fraction_ = 1.f;
};

constexpr int kHudPauseStepBackTicks = 32;

class HudPauseTick {
   public:
    int Update(int tick, bool isPaused, bool isSkipping);
    void Reset() { *this = HudPauseTick(); }

   private:
    int lastTick_ = -1;
    bool canStepBack_ = false;
};

// Tick steps (finding 61). CS2 pauses between two ticks with the next one already read, and stops on a tick itself
// only by "demo_pauseatservertick", for a tick 2 or more ahead. So a step from such a pause seeks to 2 ticks before its
// target and plays on to it. Paused on a tick itself, CS2's "demo_step_tick" plays exactly one more.
constexpr int kHudStepSeekBack = 2;
constexpr int kHudStepAheadWhilePlaying = 3;
constexpr double kHudStepNoSkipSeconds = 1.5;
constexpr double kHudStepGiveUpSeconds = 15.0;
constexpr double kHudStepPauseDueSeconds = 2.0;

enum class HudStepCommand : uint8_t { None, StepOne, PauseAt, Seek };

struct HudStepOrder {
    HudStepCommand command = HudStepCommand::None;
    bool pausesFirst = false;
    // PauseAt: "demo_resume" first; one after it would drop the pause.
    bool resumesFirst = false;
    int demoTick = -1;
};

class HudTickStepper {
   public:
    // canPauseAt: the server's tick count is known, which "demo_pauseatservertick" takes.
    HudStepOrder Press(int direction, int tick, bool isPaused, bool canPauseAt, double nowSeconds);
    HudStepOrder Update(int tick, bool isPaused, bool isSkipping, double nowSeconds);
    bool IsOnTick(int tick) const { return tick >= 0 && wholeTick_ == tick; }
    void Reset() { *this = HudTickStepper(); }

   private:
    HudStepOrder StartSeek(int targetTick, bool pausesFirst, double nowSeconds);
    void ExpectPause(int tick, bool isPaused, double nowSeconds);

    int wholeTick_ = -1;
    bool isPauseDue_ = false;
    bool hasResumed_ = false;
    int dueFromTick_ = -1;
    double dueStart_ = 0.0;
    bool isSeeking_ = false;
    bool hasSkipped_ = false;
    int targetTick_ = -1;
    double seekStart_ = 0.0;
};

// `playdemo` from a demo loads the other one without a frame in between that plays none. A demo cut short has 0 ticks.
class HudDemoWatch {
   public:
    bool HasChanged(int totalTicks);

   private:
    int totalTicks_ = 0;
};

// CS2's play button sets the timescale to 1, then unpauses, in one frame (huddemocontroller's OnPlayClicked). A pause
// keeps the timescale.
class HudResumeSpeed {
   public:
    float Update(bool isPaused, float timeScale, bool isSkipping);
    void Reset() { *this = HudResumeSpeed(); }

   private:
    bool hasFrame_ = false;
    bool wasPaused_ = false;
    float pausedTimeScale_ = 1.f;
};
