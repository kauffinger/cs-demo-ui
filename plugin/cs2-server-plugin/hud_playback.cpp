#include "hud_playback.h"

#include "hud_ticks.h"

int HudPauseTick::Update(int tick, bool isPaused, bool isSkipping) {
    if (isSkipping || lastTick_ < 0) {
        canStepBack_ = false;
        lastTick_ = tick;
        return tick;
    }

    if (isPaused) {
        canStepBack_ = true;
    }
    int back = lastTick_ - tick;
    if (canStepBack_ && back >= 1 && back <= kHudPauseStepBackTicks) {
        return lastTick_;
    }

    if (back != 0) {
        canStepBack_ = isPaused;
    }
    lastTick_ = tick;
    return tick;
}

void HudTickStepper::ExpectPause(int tick, bool isPaused, double nowSeconds) {
    isPauseDue_ = true;
    hasResumed_ = !isPaused;
    dueFromTick_ = tick;
    dueStart_ = nowSeconds;
    wholeTick_ = -1;
}

HudStepOrder HudTickStepper::StartSeek(int targetTick, bool pausesFirst, double nowSeconds) {
    HudStepOrder order;
    if (targetTick - kHudStepSeekBack < 0) {
        return order;
    }
    isSeeking_ = true;
    hasSkipped_ = false;
    targetTick_ = targetTick;
    seekStart_ = nowSeconds;
    isPauseDue_ = false;
    wholeTick_ = -1;
    order.command = HudStepCommand::Seek;
    order.pausesFirst = pausesFirst;
    order.demoTick = targetTick - kHudStepSeekBack;
    return order;
}

HudStepOrder HudTickStepper::Press(int direction, int tick, bool isPaused, bool canPauseAt, double nowSeconds) {
    HudStepOrder order;
    if (tick < 0 || direction == 0) {
        return order;
    }
    isSeeking_ = false;
    if (direction > 0) {
        if (!isPaused && canPauseAt) {
            order.command = HudStepCommand::PauseAt;
            order.demoTick = tick + kHudStepAheadWhilePlaying;
            ExpectPause(tick, false, nowSeconds);
            return order;
        }
        if (!isPaused || !canPauseAt || IsOnTick(tick)) {
            order.command = HudStepCommand::StepOne;
            ExpectPause(tick, isPaused, nowSeconds);
            return order;
        }
        return StartSeek(tick + 1, false, nowSeconds);
    }
    if (canPauseAt) {
        return StartSeek(tick - 1, !isPaused, nowSeconds);
    }
    if (tick < 1) {
        return order;
    }
    isPauseDue_ = false;
    wholeTick_ = -1;
    order.command = HudStepCommand::Seek;
    order.pausesFirst = !isPaused;
    order.demoTick = tick - 1;
    return order;
}

HudStepOrder HudTickStepper::Update(int tick, bool isPaused, bool isSkipping, double nowSeconds) {
    HudStepOrder order;
    if (isSeeking_) {
        double waited = nowSeconds - seekStart_;
        if (waited > kHudStepGiveUpSeconds) {
            isSeeking_ = false;
        } else if (isSkipping) {
            hasSkipped_ = true;
        } else {
            bool isNearTarget = tick < targetTick_ && targetTick_ - tick <= kHudStepSeekBack + 1;
            if (isNearTarget && (hasSkipped_ || waited >= kHudStepNoSkipSeconds)) {
                isSeeking_ = false;
                order.command = HudStepCommand::PauseAt;
                order.resumesFirst = isPaused;
                order.demoTick = targetTick_;
                ExpectPause(tick, isPaused, nowSeconds);
            }
        }
        return order;
    }
    if (isSkipping) {
        wholeTick_ = -1;
        isPauseDue_ = false;
        return order;
    }
    if (isPauseDue_) {
        if (!isPaused) {
            hasResumed_ = true;
        } else if (hasResumed_ || tick != dueFromTick_) {
            wholeTick_ = tick;
            isPauseDue_ = false;
        } else if (nowSeconds - dueStart_ > kHudStepPauseDueSeconds) {
            isPauseDue_ = false;
        }
        return order;
    }
    if (!isPaused || tick != wholeTick_) {
        wholeTick_ = -1;
    }
    return order;
}

float HudResumeSpeed::Update(bool isPaused, float timeScale, bool isSkipping) {
    float keep = 0.f;
    bool isResumedAtNormalSpeed = hasFrame_ && wasPaused_ && !isPaused && !isSkipping && timeScale == 1.f;
    if (isResumedAtNormalSpeed && pausedTimeScale_ > 0.f && pausedTimeScale_ < 1.f) {
        keep = pausedTimeScale_;
    }

    if (isPaused) {
        pausedTimeScale_ = timeScale;
    }
    hasFrame_ = true;
    wasPaused_ = isPaused;
    return keep;
}

float HudTickClock::Update(int tick, bool isPaused, float timeScale, double nowSeconds, float tickInterval) {
    double interval = HudTickIntervalOrDefault(tickInterval);
    double elapsed = hasTick_ ? nowSeconds - lastNow_ : 0.0;
    if (elapsed < 0.0 || elapsed > 0.25) {
        elapsed = 0.0;
    }
    double demoSeconds = isPaused ? 0.0 : elapsed * timeScale;
    lastNow_ = nowSeconds;

    bool isSmoothing = timeScale > 0.f && timeScale <= kHudSmoothMaxTimeScale;
    if (!hasTick_ || tick != tick_) {
        bool isNextTick = hasTick_ && tick == tick_ + 1;
        double carried = demoSecondsInTick_ + demoSeconds - interval;
        demoSecondsInTick_ = !isNextTick     ? interval
                             : carried > 0.0 ? (carried < demoSeconds ? carried : demoSeconds)
                                             : 0.0;
        hasTick_ = true;
        tick_ = tick;
    } else {
        demoSecondsInTick_ += demoSeconds;
    }

    if (!isSmoothing) {
        demoSecondsInTick_ = interval;
    }
    float fraction = (float)(demoSecondsInTick_ / interval);
    fraction_ = !isSmoothing ? 1.f : fraction < 0.f ? 0.f : fraction > 1.f ? 1.f : fraction;
    return fraction_;
}

bool HudDemoWatch::HasChanged(int totalTicks) {
    int before = totalTicks_;
    if (totalTicks > 0) {
        totalTicks_ = totalTicks;
    }
    return before > 0 && totalTicks > 0 && totalTicks != before;
}
