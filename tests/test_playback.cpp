#include <doctest/doctest.h>

#include <vector>

#include "hud_playback.h"
#include "hud_speed_history.h"

namespace {

struct Frame {
    int tick;
    bool isPaused;
    bool isSkipping;
};

std::vector<int> Shown(const std::vector<Frame>& frames) {
    HudPauseTick pauseTick;
    std::vector<int> shown;
    for (const Frame& frame : frames) {
        shown.push_back(pauseTick.Update(frame.tick, frame.isPaused, frame.isSkipping));
    }
    return shown;
}

bool HistoryKeeps(const std::vector<Frame>& frames, int kept, bool isSteady) {
    HudSpeedHistory history;
    HudPauseTick pauseTick;
    for (const Frame& frame : frames) {
        int tick = isSteady ? pauseTick.Update(frame.tick, frame.isPaused, frame.isSkipping) : frame.tick;
        history.Push(tick, 100.f, 250.f, true);
    }
    return history.At(kept) != nullptr;
}

std::vector<Frame> PlayedUpTo(int tick, std::vector<Frame> then) {
    std::vector<Frame> frames;
    for (int played = tick - 120; played < tick; played++) {
        frames.push_back({played, false, false});
    }
    frames.insert(frames.end(), then.begin(), then.end());
    return frames;
}

}  // namespace

const std::vector<Frame> kPauseAt1x = {
    {129850, false, false}, {129851, true, false},  {129850, true, false},
    {129850, true, false},  {129851, false, false}, {129852, false, false},
};
const std::vector<Frame> kPauseAt1xResumeBehind = {
    {129633, false, false}, {129632, true, false},  {129632, true, false},
    {129632, false, false}, {129633, false, false}, {129634, false, false},
};
const std::vector<Frame> kPauseAt4x = {
    {131362, false, false}, {131364, false, false}, {131365, true, false},  {131362, true, false},
    {131363, false, false}, {131364, false, false}, {131365, false, false}, {131366, false, false},
};

TEST_CASE("Pause: v1.0.0 took the step back for a seek and cleared the graph") {
    CHECK_FALSE(HistoryKeeps(PlayedUpTo(129850, kPauseAt1x), 129800, false));
    CHECK_FALSE(HistoryKeeps(PlayedUpTo(129633, kPauseAt1xResumeBehind), 129600, false));
    CHECK_FALSE(HistoryKeeps(PlayedUpTo(131362, kPauseAt4x), 131300, false));
}

TEST_CASE("Pause: the newest tick read stays through the pause and the resume") {
    CHECK(Shown(kPauseAt1x) == std::vector<int>{129850, 129851, 129851, 129851, 129851, 129852});
    CHECK(Shown(kPauseAt1xResumeBehind) == std::vector<int>{129633, 129633, 129633, 129633, 129633, 129634});
    CHECK(Shown(kPauseAt4x) == std::vector<int>{131362, 131364, 131365, 131365, 131365, 131365, 131365, 131366});

    CHECK(HistoryKeeps(PlayedUpTo(129850, kPauseAt1x), 129800, true));
    CHECK(HistoryKeeps(PlayedUpTo(129633, kPauseAt1xResumeBehind), 129600, true));
    CHECK(HistoryKeeps(PlayedUpTo(131362, kPauseAt4x), 131300, true));
}

TEST_CASE("Pause: a step back while playing, with no pause before, is still a seek") {
    CHECK(Shown({{100, false, false}, {101, false, false}, {99, false, false}}) == std::vector<int>{100, 101, 99});
    CHECK(Shown({{100, false, false},
                 {101, true, false},
                 {100, true, false},
                 {101, false, false},
                 {102, false, false},
                 {101, false, false}}) == std::vector<int>{100, 101, 101, 101, 102, 101});
}

TEST_CASE("Pause: skipping frames and long steps back are seeks") {
    CHECK(Shown({{100, true, false}, {99, true, true}}) == std::vector<int>{100, 99});
    CHECK(Shown({{100, true, false}, {100 - kHudPauseStepBackTicks, true, false}}) == std::vector<int>{100, 100});
    CHECK(Shown({{100, true, false}, {99 - kHudPauseStepBackTicks, true, false}}) ==
          std::vector<int>{100, 99 - kHudPauseStepBackTicks});
}

TEST_CASE("Seeks still clear the graph, paused or not") {
    std::vector<Frame> whilePlaying = {{131469, false, false},
                                       {131470, false, false},
                                       {129221, false, true},
                                       {130511, false, true},
                                       {130510, true, false}};
    CHECK(Shown(whilePlaying) == std::vector<int>{131469, 131470, 129221, 130511, 130511});
    CHECK_FALSE(HistoryKeeps(PlayedUpTo(131469, whilePlaying), 131400, true));
    CHECK(HistoryKeeps(PlayedUpTo(131469, whilePlaying), 130511, true));

    std::vector<Frame> whilePaused = {{130510, true, false}, {129220, false, true},  {129551, false, true},
                                      {129550, true, false}, {129551, false, false}, {129552, false, false}};
    CHECK(Shown(whilePaused) == std::vector<int>{130510, 129220, 129551, 129551, 129551, 129552});
    CHECK_FALSE(HistoryKeeps(PlayedUpTo(130510, whilePaused), 130450, true));
    CHECK(HistoryKeeps(PlayedUpTo(130510, whilePaused), 129551, true));
}

TEST_CASE("Tick steps: paused between two ticks, a step seeks 2 before its target and plays on to it") {
    HudTickStepper stepper;
    CHECK(stepper.Update(1000, true, false, 10.0).command == HudStepCommand::None);
    CHECK_FALSE(stepper.IsOnTick(1000));

    HudStepOrder order = stepper.Press(-1, 1000, true, true, 10.0);
    CHECK(order.command == HudStepCommand::Seek);
    CHECK(order.demoTick == 999 - kHudStepSeekBack);
    CHECK_FALSE(order.pausesFirst);
    CHECK(stepper.Update(1000, true, false, 10.01).command == HudStepCommand::None);
    CHECK(stepper.Update(1000, false, true, 10.02).command == HudStepCommand::None);
    CHECK(stepper.Update(400, false, true, 10.3).command == HudStepCommand::None);
    CHECK(stepper.Update(400, true, false, 10.31).command == HudStepCommand::None);
    CHECK(stepper.Update(997, true, true, 10.5).command == HudStepCommand::None);
    order = stepper.Update(997, true, false, 10.51);
    CHECK(order.command == HudStepCommand::PauseAt);
    CHECK(order.demoTick == 999);
    CHECK(order.resumesFirst);
    CHECK(stepper.Update(997, true, false, 10.52).command == HudStepCommand::None);
    CHECK(stepper.Update(998, false, false, 10.53).command == HudStepCommand::None);
    CHECK(stepper.Update(999, true, false, 10.55).command == HudStepCommand::None);
    CHECK(stepper.IsOnTick(999));

    SUBCASE("on a tick itself, forward is CS2's own step, and stays on a tick") {
        order = stepper.Press(1, 999, true, true, 11.0);
        CHECK(order.command == HudStepCommand::StepOne);
        CHECK(stepper.Update(999, true, false, 11.01).command == HudStepCommand::None);
        CHECK_FALSE(stepper.IsOnTick(999));
        stepper.Update(999, false, false, 11.02);
        stepper.Update(1000, true, false, 11.04);
        CHECK(stepper.IsOnTick(1000));
        // The whole step inside one frame.
        CHECK(stepper.Press(1, 1000, true, true, 12.0).command == HudStepCommand::StepOne);
        stepper.Update(1001, true, false, 12.02);
        CHECK(stepper.IsOnTick(1001));
    }
    SUBCASE("forward from between two ticks seeks too, to land on the next") {
        stepper.Update(999, false, false, 11.0);
        stepper.Update(1040, true, false, 12.0);
        CHECK_FALSE(stepper.IsOnTick(1040));
        order = stepper.Press(1, 1040, true, true, 12.1);
        CHECK(order.command == HudStepCommand::Seek);
        CHECK(order.demoTick == 1041 - kHudStepSeekBack);
    }
    SUBCASE("a seek or a resume by someone else leaves the tick") {
        stepper.Update(999, true, true, 11.0);
        CHECK_FALSE(stepper.IsOnTick(999));
    }
    SUBCASE("a step that never paused is forgotten") {
        CHECK(stepper.Press(1, 999, true, true, 11.0).command == HudStepCommand::StepOne);
        stepper.Update(999, true, false, 11.0 + kHudStepPauseDueSeconds + 0.1);
        stepper.Update(999, true, false, 11.0 + kHudStepPauseDueSeconds + 0.2);
        CHECK_FALSE(stepper.IsOnTick(999));
    }
}

TEST_CASE("Tick steps: while playing, forward pauses a few ticks on, back pauses first") {
    HudTickStepper stepper;
    HudStepOrder order = stepper.Press(1, 2000, false, true, 5.0);
    CHECK(order.command == HudStepCommand::PauseAt);
    CHECK(order.demoTick == 2000 + kHudStepAheadWhilePlaying);
    CHECK_FALSE(order.resumesFirst);
    stepper.Update(2001, false, false, 5.01);
    stepper.Update(2003, true, false, 5.05);
    CHECK(stepper.IsOnTick(2003));

    order = stepper.Press(-1, 3000, false, true, 6.0);
    CHECK(order.command == HudStepCommand::Seek);
    CHECK(order.pausesFirst);
    CHECK(order.demoTick == 2999 - kHudStepSeekBack);
    // A seek CS2 showed no skipped frame for counts once the tick is there.
    CHECK(stepper.Update(2997, true, false, 6.1).command == HudStepCommand::None);
    CHECK(stepper.Update(3001, true, false, 6.0 + kHudStepNoSkipSeconds + 0.1).command == HudStepCommand::None);
    CHECK(stepper.Update(2997, true, false, 6.0 + kHudStepNoSkipSeconds + 0.2).command == HudStepCommand::PauseAt);
}

TEST_CASE("Tick steps: without the server's tick count, CS2's own step and a plain seek; nothing before tick 0") {
    HudTickStepper stepper;
    CHECK(stepper.Press(1, 500, true, false, 1.0).command == HudStepCommand::StepOne);
    HudStepOrder order = stepper.Press(-1, 500, false, false, 2.0);
    CHECK(order.command == HudStepCommand::Seek);
    CHECK(order.demoTick == 499);
    CHECK(order.pausesFirst);
    CHECK(stepper.Update(499, true, false, 2.5).command == HudStepCommand::None);
    CHECK(stepper.Press(-1, 0, true, false, 3.0).command == HudStepCommand::None);
    CHECK(stepper.Press(-1, 2, true, true, 3.0).command == HudStepCommand::None);
    CHECK(stepper.Press(1, -1, true, true, 3.0).command == HudStepCommand::None);

    // A seek that never lands is given up.
    CHECK(stepper.Press(-1, 1000, true, true, 10.0).command == HudStepCommand::Seek);
    CHECK(stepper.Update(400, true, true, 10.0 + kHudStepGiveUpSeconds + 1.0).command == HudStepCommand::None);
    CHECK(stepper.Update(997, true, false, 10.0 + kHudStepGiveUpSeconds + 2.0).command == HudStepCommand::None);
}

TEST_CASE("Resume speed: CS2's play button after a pause in slow motion gets the speed back") {
    HudResumeSpeed keeper;
    CHECK(keeper.Update(false, 0.1f, false) == 0.f);
    CHECK(keeper.Update(true, 0.1f, false) == 0.f);
    CHECK(keeper.Update(true, 0.1f, false) == 0.f);
    CHECK(keeper.Update(false, 1.f, false) == 0.1f);
    CHECK(keeper.Update(false, 1.f, false) == 0.f);
    CHECK(keeper.Update(false, 0.1f, false) == 0.f);
}

TEST_CASE("Resume speed: every slow speed, the one at the time of the resume") {
    for (float speed : {0.1f, 0.25f, 0.5f}) {
        HudResumeSpeed keeper;
        keeper.Update(false, speed, false);
        keeper.Update(true, speed, false);
        CHECK(keeper.Update(false, 1.f, false) == speed);
    }

    HudResumeSpeed keeper;
    keeper.Update(true, 0.25f, false);
    keeper.Update(true, 0.5f, false);
    CHECK(keeper.Update(false, 1.f, false) == 0.5f);
}

TEST_CASE("Resume speed: nothing to do otherwise") {
    SUBCASE("paused at 1x") {
        HudResumeSpeed keeper;
        keeper.Update(true, 1.f, false);
        CHECK(keeper.Update(false, 1.f, false) == 0.f);
    }
    SUBCASE("fast playback isn't kept") {
        HudResumeSpeed keeper;
        keeper.Update(true, 4.f, false);
        CHECK(keeper.Update(false, 1.f, false) == 0.f);
    }
    SUBCASE("resumed at the same slow speed (demo_resume, CS2's speed bar)") {
        HudResumeSpeed keeper;
        keeper.Update(true, 0.1f, false);
        CHECK(keeper.Update(false, 0.1f, false) == 0.f);
    }
    SUBCASE("resumed at another slow speed on CS2's speed bar") {
        HudResumeSpeed keeper;
        keeper.Update(true, 0.1f, false);
        CHECK(keeper.Update(false, 0.25f, false) == 0.f);
    }
    SUBCASE("set to 1x while playing") {
        HudResumeSpeed keeper;
        keeper.Update(false, 0.1f, false);
        CHECK(keeper.Update(false, 1.f, false) == 0.f);
    }
    SUBCASE("a seek out of the pause") {
        HudResumeSpeed keeper;
        keeper.Update(true, 0.1f, false);
        CHECK(keeper.Update(false, 1.f, true) == 0.f);
    }
    SUBCASE("first frame") {
        HudResumeSpeed keeper;
        CHECK(keeper.Update(false, 1.f, false) == 0.f);
    }
    SUBCASE("after a reset") {
        HudResumeSpeed keeper;
        keeper.Update(true, 0.1f, false);
        keeper.Reset();
        CHECK(keeper.Update(false, 1.f, false) == 0.f);
    }
}

TEST_CASE("Tick clock: no blending at normal speed") {
    HudTickClock clock;
    CHECK(clock.Update(100, false, 1.f, 0.0, 1.f / 64.f) == 1.f);
    CHECK(clock.Update(101, false, 1.f, 0.016, 1.f / 64.f) == 1.f);
    CHECK(clock.Update(101, false, 1.f, 0.020, 1.f / 64.f) == 1.f);
}

TEST_CASE("Tick clock: glides from the previous tick to this one in slow motion") {
    const float interval = 1.f / 64.f;
    HudTickClock clock;
    clock.Update(100, false, 0.1f, 0.0, interval);
    CHECK(clock.Update(101, false, 0.1f, 0.010, interval) == doctest::Approx(0.064f).epsilon(0.01));
    CHECK(clock.Update(101, false, 0.1f, 0.010 + 0.078125, interval) == doctest::Approx(0.564f).epsilon(0.01));
    CHECK(clock.Update(101, false, 0.1f, 0.010 + 0.2, interval) == 1.f);
}

TEST_CASE("Tick clock: carries the time past the tick into the next one") {
    const float interval = 1.f / 64.f;
    HudTickClock clock;
    clock.Update(100, false, 0.1f, 0.0, interval);
    clock.Update(101, false, 0.1f, 0.0, interval);
    clock.Update(101, false, 0.1f, 0.15, interval);
    CHECK(clock.Update(102, false, 0.1f, 0.17, interval) == doctest::Approx(0.088f).epsilon(0.01));
}

TEST_CASE("Tick clock: back in step on the tick after a seek") {
    const float interval = 1.f / 64.f;
    const double frame = 1.0 / 30.0;
    HudTickClock clock;
    double now = 0.0;
    clock.Update(5000, false, 0.1f, now, interval);
    int tick = 5000;
    double tickEnds = interval / 0.1;
    float firstOfTick = 1.f;
    for (int i = 0; i < 60; i++) {
        now += frame;
        if (now >= tickEnds) {
            tick++;
            tickEnds += interval / 0.1;
            firstOfTick = clock.Update(tick, false, 0.1f, now, interval);
            CHECK(firstOfTick <= 0.22f);
        } else {
            clock.Update(tick, false, 0.1f, now, interval);
        }
    }
}

TEST_CASE("Tick clock: holds while paused, restarts on a seek, ignores hitches") {
    const float interval = 1.f / 64.f;
    HudTickClock clock;
    clock.Update(100, false, 0.25f, 0.0, interval);
    clock.Update(101, false, 0.25f, 0.0, interval);
    float half = clock.Update(101, false, 0.25f, 0.03125, interval);
    CHECK(half == doctest::Approx(0.5f));
    CHECK(clock.Update(101, true, 0.25f, 5.0, interval) == doctest::Approx(half));
    CHECK(clock.Update(101, false, 0.25f, 5.01, interval) == doctest::Approx(0.66f).epsilon(0.01));
    CHECK(clock.Update(5000, false, 0.25f, 5.02, interval) == 1.f);
    float before = clock.Update(5001, false, 0.25f, 5.03, interval);
    CHECK(clock.Update(5001, false, 0.25f, 9.0, interval) == doctest::Approx(before));
}

TEST_CASE("Tick clock: turns blending on and off with the timescale") {
    const float interval = 1.f / 64.f;
    HudTickClock clock;
    clock.Update(100, false, 1.f, 0.0, interval);
    clock.Update(101, false, 1.f, 0.016, interval);
    CHECK(clock.Update(101, false, 0.1f, 0.03, interval) == 1.f);
    CHECK(clock.Update(102, false, 0.1f, 0.04, interval) == doctest::Approx(0.064f).epsilon(0.01));
    CHECK(clock.Update(102, false, 2.f, 0.05, interval) == 1.f);
}

TEST_CASE("demo watch: another demo is one with another length, and a length not read yet says nothing") {
    HudDemoWatch watch;
    CHECK_FALSE(watch.HasChanged(0));
    CHECK_FALSE(watch.HasChanged(130000));
    CHECK_FALSE(watch.HasChanged(130000));
    CHECK_FALSE(watch.HasChanged(0));
    CHECK_FALSE(watch.HasChanged(130000));
    CHECK(watch.HasChanged(98000));
    CHECK_FALSE(watch.HasChanged(98000));
}
