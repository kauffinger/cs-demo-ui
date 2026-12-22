#define _CRT_SECURE_NO_WARNINGS
#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "history_test_file.h"
#include "hud_fire_bullets.h"
#include "hud_game_shot.h"
#include "hud_history_file.h"
#include "hud_history_store.h"
#include "hud_live_shot.h"
#include "hud_recovery.h"
#include "hud_shot_index.h"
#include "hud_shots.h"
#include "hud_tally.h"
#include "hud_weapon.h"

namespace {

const uint8_t kMovingGlockMm1[] = {
    0x0a, 0x0f, 0x0d, 0x5f, 0xde, 0xd9, 0xc2, 0x15, 0xe1, 0x83, 0xc0, 0x43, 0x1d, 0x60, 0x8a, 0x7a, 0x42, 0x12,
    0x0f, 0x0d, 0xc5, 0x68, 0x31, 0x40, 0x15, 0xf0, 0x77, 0xce, 0x42, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x18, 0x84,
    0x81, 0x91, 0x01, 0x20, 0x00, 0x28, 0xd0, 0xce, 0xb6, 0x9f, 0x07, 0x35, 0xe4, 0x41, 0x16, 0x00, 0x3d, 0x10,
    0x41, 0x7f, 0x3c, 0x45, 0x00, 0x00, 0x00, 0x00, 0x4d, 0x6f, 0x12, 0x03, 0x3b, 0x50, 0x02, 0x58, 0x04, 0x65,
    0x00, 0x00, 0x00, 0x00, 0x6a, 0x0f, 0x0d, 0x78, 0xba, 0xe0, 0xc2, 0x15, 0xbb, 0x52, 0xc0, 0x43, 0x1d, 0xa0,
    0x98, 0x93, 0xbf, 0x70, 0x14, 0x78, 0x00, 0x82, 0x01, 0x2d, 0x0a, 0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15,
    0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x10, 0x9c, 0x21, 0x1d, 0xac, 0x29, 0x92, 0x3d, 0x20,
    0x96, 0x21, 0x2d, 0x9e, 0x6b, 0x7e, 0x3f, 0x35, 0xf6, 0x80, 0x23, 0x3c, 0x3d, 0x00, 0x00, 0x00, 0x00, 0x40,
    0x00, 0x88, 0x01, 0x00, 0x90, 0x01, 0x00, 0x98, 0x01, 0x9b, 0x21,
};
const uint8_t kRecoveredGlockFaceit1[] = {
    0x0a, 0x0f, 0x0d, 0x00, 0x00, 0x80, 0x3f, 0x15, 0x00, 0x00, 0x00, 0x40, 0x1d, 0x00, 0x00, 0x40, 0x40, 0x12,
    0x0f, 0x0d, 0x00, 0x00, 0x80, 0x40, 0x15, 0x00, 0x00, 0xa0, 0x40, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x18, 0xff,
    0xff, 0xff, 0x07, 0x20, 0x00, 0x28, 0x07, 0x35, 0x79, 0x01, 0xe8, 0x00, 0x3d, 0x3e, 0x92, 0xbb, 0x3b, 0x45,
    0x1a, 0x02, 0x97, 0x3e, 0x4d, 0x6f, 0x12, 0x03, 0x3b, 0x50, 0x02, 0x58, 0x04, 0x65, 0x00, 0x00, 0x00, 0x00,
    0x6a, 0x0f, 0x0d, 0x00, 0x00, 0x80, 0x3f, 0x15, 0x00, 0x00, 0x00, 0x40, 0x1d, 0x00, 0x00, 0x74, 0xc2, 0x70,
    0x14, 0x78, 0x00, 0x88, 0x01, 0x00, 0x90, 0x01, 0x00, 0x98, 0x01, 0xab, 0x72,
};
const uint8_t kPunchedP2000Mm1[] = {
    0x0a, 0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x80, 0x42, 0x12,
    0x0f, 0x0d, 0x00, 0x00, 0x80, 0x3f, 0x15, 0x00, 0x00, 0x00, 0x40, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x18, 0xff,
    0xff, 0xff, 0x07, 0x20, 0x00, 0x28, 0x63, 0x35, 0xdc, 0x41, 0x44, 0x00, 0x3d, 0x32, 0x6c, 0xe4, 0x3c, 0x45,
    0x00, 0x00, 0x40, 0x40, 0x4d, 0x6f, 0x12, 0x03, 0x3b, 0x50, 0x02, 0x58, 0x20, 0x65, 0x00, 0x00, 0x00, 0x00,
    0x6a, 0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x70,
    0x14, 0x78, 0x00, 0x82, 0x01, 0x2f, 0x0a, 0x0f, 0x0d, 0x7d, 0x0e, 0x0d, 0xc1, 0x15, 0x00, 0x00, 0x00, 0x00,
    0x1d, 0x00, 0x00, 0x00, 0x00, 0x10, 0xf7, 0xd9, 0x02, 0x1d, 0x54, 0x19, 0xd9, 0x3e, 0x20, 0xf3, 0xd9, 0x02,
    0x2d, 0x00, 0x00, 0x00, 0x3f, 0x35, 0x00, 0x00, 0x00, 0x00, 0x3d, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x88,
    0x01, 0x00, 0x90, 0x01, 0x00, 0x98, 0x01, 0xf7, 0xd9, 0x02,
};
const uint8_t kNegativeAttackTick[] = {
    0x0a, 0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x12,
    0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x18, 0xff,
    0xff, 0xff, 0x07, 0x20, 0x01, 0x28, 0x01, 0x35, 0xff, 0xff, 0xff, 0x00, 0x3d, 0x00, 0x00, 0x00, 0x3f, 0x45,
    0x00, 0x00, 0x00, 0x00, 0x4d, 0x00, 0x00, 0x80, 0x3e, 0x50, 0x02, 0x58, 0x09, 0x65, 0x00, 0x00, 0x00, 0x00,
    0x6a, 0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x70,
    0x14, 0x78, 0x00, 0x82, 0x01, 0x34, 0x0a, 0x0f, 0x0d, 0x00, 0x00, 0x80, 0x3f, 0x15, 0x00, 0x00, 0x00, 0x40,
    0x1d, 0x00, 0x00, 0x40, 0x40, 0x10, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01, 0x1d, 0x00,
    0x00, 0x80, 0x3e, 0x20, 0x00, 0x2d, 0x00, 0x00, 0x00, 0x00, 0x35, 0x00, 0x00, 0x00, 0x3e, 0x3d, 0x00, 0x00,
    0x80, 0x3d, 0x40, 0x00, 0x88, 0x01, 0x00, 0x90, 0x01, 0x00, 0x98, 0x01, 0x7b,
};

const HudWeapon kFrozenGlock = {4,
                                "weapon_glock",
                                240.f,
                                240.f,
                                HudWeaponCategory::Pistol,
                                {0.2f, 0.33f, 0.2f, 0.33f, 0, 5},
                                {0.15f, 0.3f},
                                {{0.0056f, 0.0056f}, {0.0042f, 0.003f}, {0.056f, 0.045f}},
                                true};
const HudWeapon kFrozenUsp = {61,
                              "weapon_usp_silencer",
                              240.f,
                              240.f,
                              HudWeaponCategory::Pistol,
                              {0.349532f, 0.349532f, 0.291277f, 0.291277f, 3, 10},
                              {0.17f, 0.17f},
                              {{0.0049f, 0.0049f}, {0.00368f, 0.00368f}, {0.071f, 0.052f}},
                              true};
const HudWeapon kFrozenP2000 = {32,
                                "weapon_hkp2000",
                                240.f,
                                240.f,
                                HudWeaponCategory::Pistol,
                                {0.349532f, 0.349532f, 0.291277f, 0.291277f, 3, 10},
                                {0.17f, 0.17f},
                                {{0.0049f, 0.0049f}, {0.00368f, 0.00368f}, {0.05f, 0.01315f}}};
const HudWeapon kFrozenP90 = {19,
                              "weapon_p90",
                              230.f,
                              230.f,
                              HudWeaponCategory::Smg,
                              {0.372098f, 0.372098f, 0.265784f, 0.265784f, 2, 5},
                              {0.07f, 0.07f},
                              {{0.01365f, 0.01365f}, {0.01024f, 0.01024f}, {0.00285f, 0.00285f}}};
const HudWeapon kFrozenMp9 = {34,
                              "weapon_mp9",
                              240.f,
                              240.f,
                              HudWeaponCategory::Smg,
                              {0.25789f, 0.25789f, 0.184207f, 0.184207f, 2, 5},
                              {0.07f, 0.07f},
                              {{0.009f, 0.009f}, {0.008f, 0.008f}, {0.0037f, 0.0037f}}};
const HudWeapon kFrozenAwp = {9,
                              "weapon_awp",
                              200.f,
                              100.f,
                              HudWeaponCategory::Sniper,
                              {0.34539f, 0.34539f, 0.24671f, 0.24671f, 2, 5},
                              {1.455f, 1.455f},
                              {{0.0808f, 0.002f}, {0.0606f, 0.0015f}, {0.05385f, 0.05385f}},
                              true,
                              true};
const HudWeapon kFrozenAug = {8,
                              "weapon_aug",
                              220.f,
                              150.f,
                              HudWeaponCategory::Rifle,
                              {0.429727f, 0.429727f, 0.30552f, 0.30552f, 2, 5},
                              {0.1f, 0.1f},
                              {{0.0049f, 0.00368f}, {0.00368f, 0.00311f}, {0.00729f, 0.00729f}},
                              true};
const HudWeapon kFrozenTec9 = {30,
                               "weapon_tec9",
                               240.f,
                               240.f,
                               HudWeaponCategory::Pistol,
                               {0.391f, 0.391f, 0.315f, 0.315f, 3, 10},
                               {0.12f, 0.12f},
                               {{0.0049f, 0.00903f}, {0.00368f, 0.00727f}, {0.045f, 0.03688f}}};
const HudWeapon kFrozenElite = {2,
                                "weapon_elite",
                                240.f,
                                240.f,
                                HudWeaponCategory::Pistol,
                                {0.524989f, 0.524989f, 0.437491f, 0.437491f, 3, 10},
                                {0.12f, 0.12f},
                                {{0.007f, 0.01f}, {0.00525f, 0.0075f}, {0.01116f, 0.01196f}}};
constexpr float kTick = 1.f / 64.f;

HudFireRecord Record(float inaccuracy, float spread, float recoilIndex) {
    HudFireRecord r;
    r.inaccuracy = inaccuracy;
    r.spread = spread;
    r.recoilIndex = recoilIndex;
    return r;
}

HudFireRecord WithExtra(HudFireRecord r, float move, float air) {
    r.hasExtra = true;
    r.inaccuracyMove = move;
    r.inaccuracyAir = air;
    return r;
}

HudShotFacts Grounded(const HudWeapon* weapon, int modeIndex, const HudFireRecord& record, float penaltyBefore) {
    HudShotFacts f;
    f.weapon = weapon;
    f.modeIndex = modeIndex;
    f.isOnGround = 1;
    f.wasOnGround = 1;
    f.isCrouched = 0;
    f.hasRecord = true;
    f.record = record;
    f.hasPenaltyBefore = true;
    f.penaltyBefore = penaltyBefore;
    return f;
}

HudTickState Held(int ground, uint16_t item, int modeIndex, int crouched = 0) {
    HudTickState s;
    s.isCrouched = (int8_t)crouched;
    s.isOnGround = (int8_t)ground;
    s.heldItemDef = item;
    s.heldModeIndex = (int8_t)modeIndex;
    return s;
}

void Note(HudRecoveryClock& clock, int from, int to, const HudTickState& state) {
    for (int tick = from; tick <= to; tick++) {
        clock.Note(tick, state);
    }
}

HudShotGame Fired(const HudWeapon& weapon, int modeIndex, float excess) {
    HudShotGame g;
    g.hasRecord = true;
    g.isJudged = true;
    g.verdict = HudShotVerdict::Accurate;
    g.hasBase = true;
    g.modeIndex = modeIndex;
    g.base = weapon.inaccuracy.stand[modeIndex];
    g.fire = weapon.inaccuracy.fire[modeIndex];
    g.hasPenalty = true;
    g.penalty = g.base + excess;
    return g;
}

}  // namespace

TEST_CASE("FireBullets record: the fields the rules use, read from the wire bytes") {
    HudFireBullets r;
    REQUIRE(HudDecodeFireBullets(kMovingGlockMm1, sizeof(kMovingGlockMm1), &r));
    CHECK(r.player == 1458660u);
    CHECK(HudFireBulletsEntityIndex(r.player) == 484);
    CHECK(r.tick == 4251);
    CHECK(r.itemDef == 4u);
    CHECK(r.mode == 0u);
    CHECK(r.values.inaccuracy == 0.015579477f);
    CHECK(r.values.spread == 0.00200000009f);
    CHECK(r.values.recoilIndex == 0.f);
    REQUIRE(r.values.hasExtra);
    CHECK(r.values.inaccuracyMove == 0.00997947715f);
    CHECK(r.values.inaccuracyAir == 0.f);
    CHECK(r.attackTick == 4252);
    CHECK(r.attackFrac == 0.0713685453f);

    REQUIRE(HudDecodeFireBullets(kRecoveredGlockFaceit1, sizeof(kRecoveredGlockFaceit1), &r));
    CHECK(HudFireBulletsEntityIndex(r.player) == 377);
    CHECK(r.tick == 14635);
    CHECK(r.values.inaccuracy == 0.00572422054f);
    CHECK(r.values.recoilIndex == 0.294937909f);
    CHECK_FALSE(r.values.hasExtra);

    REQUIRE(HudDecodeFireBullets(kPunchedP2000Mm1, sizeof(kPunchedP2000Mm1), &r));
    CHECK(HudFireBulletsEntityIndex(r.player) == 476);
    CHECK(r.itemDef == 32u);
    CHECK(r.values.recoilIndex == 3.f);
    CHECK(r.aimPunch[0] == -8.81603718f);
    CHECK(r.aimPunch[1] == 0.f);

    REQUIRE(HudDecodeFireBullets(kNegativeAttackTick, sizeof(kNegativeAttackTick), &r));
    CHECK(r.attackTick == -1);
    CHECK(HudFireBulletsEntityIndex(r.player) == -1);
    CHECK(r.mode == 1u);
    CHECK(r.aimPunch[2] == 3.f);
    CHECK(r.values.inaccuracyMove == 0.125f);
    CHECK(r.values.inaccuracyAir == 0.0625f);
}

TEST_CASE("FireBullets record: cut short or not protobuf is refused, fields it doesn't know are skipped") {
    HudFireBullets r;
    CHECK_FALSE(HudDecodeFireBullets(kMovingGlockMm1, sizeof(kMovingGlockMm1) - 1, &r));
    CHECK_FALSE(HudDecodeFireBullets(kMovingGlockMm1, 110, &r));
    const uint8_t reset[] = {0x3f, 0x00};
    CHECK_FALSE(HudDecodeFireBullets(reset, sizeof(reset), &r));
    const uint8_t zero[] = {0x05, 0x00, 0x00, 0x00, 0x00};
    CHECK_FALSE(HudDecodeFireBullets(zero, sizeof(zero), &r));
    std::vector<uint8_t> more(kRecoveredGlockFaceit1, kRecoveredGlockFaceit1 + sizeof(kRecoveredGlockFaceit1));
    const uint8_t added[] = {0xc0, 0x02, 0x96, 0x01, 0xc9, 0x02, 1, 2, 3, 4, 5, 6, 7, 8};
    more.insert(more.end(), added, added + sizeof(added));
    REQUIRE(HudDecodeFireBullets(more.data(), more.size(), &r));
    CHECK(r.tick == 14635);
    CHECK(r.values.inaccuracy == 0.00572422054f);
    REQUIRE(HudDecodeFireBullets(nullptr, 0, &r));
    CHECK(HudFireBulletsEntityIndex(r.player) == -1);
}

TEST_CASE("FireBullets store: a shot's record by pawn, gun and the shot time's whole tick") {
    HudFireBulletsStore store;
    HudFireBullets a;
    a.player = 1458660;
    a.tick = 4251;
    a.itemDef = 4;
    a.values.inaccuracy = 0.1f;
    store.Add(a);
    HudFireBullets b = a;
    b.tick = 4262;
    b.values.inaccuracy = 0.2f;
    store.Add(b);
    HudFireBullets other = a;
    other.player = 15204729;
    store.Add(other);
    CHECK(store.Count() == 3);

    CHECK(HudFireBulletsTickOf(66.4250488f, kTick) == 4251);
    CHECK(HudFireBulletsTickOf(87.578125f, kTick) == 5605);

    const HudFireBullets* found = store.Find(484, 4, 4251, 1);
    REQUIRE(found != nullptr);
    CHECK(found->values.inaccuracy == 0.1f);
    CHECK(store.Find(484, 4, 4252, 1) == found);
    CHECK(store.Find(484, 4, 4253, 1) == nullptr);
    CHECK(store.Find(484, 7, 4251, 1) == nullptr);
    CHECK(store.Find(484, 0, 4251, 1) == found);
    CHECK(store.Find(485, 4, 4251, 1) == nullptr);
    CHECK(store.Find(377, 4, 4251, 1) != nullptr);
    CHECK(store.Find(484, 4, 4261, 1)->tick == 4262);

    a.values.inaccuracy = 0.3f;
    store.Add(a);
    CHECK(store.Count() == 3);
    CHECK(store.Find(484, 4, 4251, 0)->values.inaccuracy == 0.3f);

    HudFireBullets old = a;
    old.tick = 0;
    old.itemDef = 9;
    store.Add(old);
    CHECK(store.Find(484, 9, 0, 1) == nullptr);

    for (int i = 0; i < kHudFireBulletsKept; i++) {
        HudFireBullets r = a;
        r.player = 100;
        r.tick = 10000 + 10 * i;
        store.Add(r);
    }
    CHECK(store.Count() == kHudFireBulletsKept);
    CHECK(store.Find(484, 4, 4251, 1) == nullptr);
    CHECK(store.Find(100, 4, 10000 + 10 * (kHudFireBulletsKept - 1), 0) != nullptr);
    store.Clear();
    CHECK(store.Count() == 0);
}

TEST_CASE("Rule V: Extra's movement term, else the inaccuracy less the penalty of the tick before") {
    HudShotFacts moving = Grounded(
        &kFrozenGlock, 0, WithExtra(Record(0.015579477f, 0.00200000009f, 0.f), 0.00997947715f, 0.f), 0.0055999998f);
    HudShotGame game = HudJudgeShot(moving, kTick);
    CHECK(game.hasRecord);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Moving);
    CHECK(game.penalty == doctest::Approx(0.0055999998).epsilon(1e-6));
    CHECK(game.base == 0.0056f);
    CHECK(game.fire == 0.056f);

    HudShotFacts still =
        Grounded(&kFrozenUsp, 1, WithExtra(Record(0.00490000239f, 0.0015f, 0.f), 0.f, 0.f), 0.00490000239f);
    game = HudJudgeShot(still, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    still.record.hasExtra = false;
    game = HudJudgeShot(still, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.penalty == 0.00490000239f);

    game = HudJudgeShot(Grounded(&kFrozenGlock, 0, Record(0.0228094496f, 0.002f, 1.f), 0.0189645272f), kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Moving);
    CHECK(game.penalty == 0.0189645272f);
}

TEST_CASE("Rule V: the shot tick's own recovery ran first, so the term is against one more tick of it") {
    HudShotFacts f = Grounded(&kFrozenGlock, 0, Record(0.00572422054f, 0.002f, 0.294937909f), 0.00574870268f);
    HudShotGame game = HudJudgeShot(f, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.penalty == doctest::Approx(0.00572422054).epsilon(1e-5));
    CHECK(game.penalty < 0.00574870268f);
    f.isCrouched = 1;
    game = HudJudgeShot(f, kTick);
    CHECK(game.verdict == HudShotVerdict::Moving);
    f.isCrouched = 0;
    f.weapon = nullptr;
    CHECK_FALSE(HudJudgeShot(f, kTick).isJudged);

    const HudWeapon* ak = FindHudWeapon(7);
    REQUIRE(ak != nullptr);
    double base = ak->inaccuracy.stand[0];
    double time = HudRecoveryTimeFor(ak->recovery, false, 3);
    CHECK(time == doctest::Approx(0.414));
    float decayed = (float)(base + (0.05 - base) * std::pow(10.0, -1.0 / 64.0 / time));
    HudShotFacts spray = Grounded(ak, 0, Record(decayed, 0.0006f, 2.98f), 0.05f);
    spray.hasRecoilIndexBefore = true;
    spray.recoilIndexBefore = 3.02f;
    game = HudJudgeShot(spray, kTick);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.penalty == doctest::Approx(decayed).epsilon(1e-6));
    spray.hasRecoilIndexBefore = false;
    CHECK(HudJudgeShot(spray, kTick).verdict == HudShotVerdict::Moving);

    HudShotFacts extra =
        Grounded(&kFrozenUsp, 1, WithExtra(Record(0.00493511744f, 0.0015f, 0.f), 0.f, 0.f), 0.00493892469f);
    game = HudJudgeShot(extra, kTick);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.penalty == 0.00493511744f);
}

TEST_CASE("Rule V: in the air, a landing tick, no record, no ground state") {
    HudFireRecord record = Record(0.184207767f, 0.001f, 6.f);
    HudShotFacts landing = Grounded(&kFrozenP90, 0, WithExtra(record, 0.0309999995f, 0.f), 0.114164971f);
    landing.wasOnGround = 0;
    HudShotGame game = HudJudgeShot(landing, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Moving);
    HudShotFacts faceit = Grounded(&kFrozenMp9, 0, Record(0.109694801f, 0.0006f, 0.f), 0.0590000004f);
    faceit.wasOnGround = 0;
    game = HudJudgeShot(faceit, kTick);
    CHECK(game.hasRecord);
    CHECK_FALSE(game.isJudged);
    CHECK(game.hasPenalty);
    CHECK(game.penalty == 0.0590000004f);
    faceit.wasOnGround = -1;
    CHECK_FALSE(HudJudgeShot(faceit, kTick).isJudged);

    HudShotFacts air = Grounded(&kFrozenMp9, 0, Record(0.2f, 0.0006f, 0.f), 0.2f);
    air.isOnGround = 0;
    game = HudJudgeShot(air, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::InAir);
    CHECK(game.penalty == 0.2f);
    HudShotFacts takeOff =
        Grounded(&kFrozenMp9, 0, WithExtra(Record(0.39647114f, 0.0006f, 5.f), 0.15020165f, 0.0990995f), 0.017918732f);
    takeOff.isOnGround = 0;
    game = HudJudgeShot(takeOff, kTick);
    CHECK(game.verdict == HudShotVerdict::InAir);
    CHECK(game.hasPenalty);
    CHECK(game.penalty == doctest::Approx(0.39647114 - 0.15020165 - 0.0990995).epsilon(1e-6));
    takeOff.hasPenaltyBefore = false;
    CHECK(HudJudgeShot(takeOff, kTick).hasPenalty);
    takeOff.hasPenaltyBefore = true;
    takeOff.isOnGround = -1;
    game = HudJudgeShot(takeOff, kTick);
    CHECK(game.hasPenalty);
    CHECK(game.penalty == 0.017918732f);
    air.isOnGround = -1;
    CHECK_FALSE(HudJudgeShot(air, kTick).isJudged);
    HudShotFacts none = Grounded(&kFrozenGlock, 0, Record(0.f, 0.f, 0.f), 0.0123f);
    none.hasRecord = false;
    game = HudJudgeShot(none, kTick);
    CHECK_FALSE(game.hasRecord);
    CHECK_FALSE(game.isJudged);
    CHECK(game.penalty == 0.0123f);
    CHECK_FALSE(game.hasPunch);
}

TEST_CASE("Rule V: the mode index picks the base; the Dual Berettas' is always 0") {
    HudShotFacts awp =
        Grounded(&kFrozenAwp, 1, WithExtra(Record(0.00350780878f, 0.0002f, 0.f), 0.f, 0.f), 0.00350780878f);
    HudShotGame game = HudJudgeShot(awp, kTick);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.base == 0.002f);
    CHECK(game.fire == 0.05385f);
    CHECK(game.modeIndex == 1);
    awp.isCrouched = 1;
    CHECK(HudJudgeShot(awp, kTick).base == 0.002f);
    awp.modeIndex = 0;
    awp.record.mode = 1;
    game = HudJudgeShot(awp, kTick);
    CHECK(game.modeIndex == 1);
    CHECK(game.base == 0.002f);
    awp.record.mode = 0;
    CHECK(HudJudgeShot(awp, kTick).base == 0.0808f);
    HudShotFacts elite = Grounded(&kFrozenElite, 1, Record(0.01f, 0.f, 0.f), 0.01f);
    CHECK(HudJudgeShot(elite, kTick).base == 0.007f);
    CHECK(HudGameModeIndex(&kFrozenElite, 1) == 0);
    CHECK(HudGameModeIndex(&kFrozenAwp, 1) == 1);
    CHECK(HudGameModeIndex(nullptr, 1) == 1);
    CHECK(HudGameModeIndex(&kFrozenAwp, -1) == 0);
}

TEST_CASE("Speed rule with a record: the limit of the record's mode; a scope that can't be read stays unknown") {
    HudShotFacts awp = Grounded(&kFrozenAwp, 0, Record(0.0808f, 0.0002f, 0.f), 0.0808f);
    awp.record.mode = 1;
    HudShotGame game = HudJudgeShot(awp, kTick);
    CHECK(game.hasThreshold);
    CHECK(game.threshold == GetHudAccuracyThreshold(100.f));
    awp.record.mode = 0;
    CHECK(HudJudgeShot(awp, kTick).threshold == GetHudAccuracyThreshold(200.f));
    awp.hasRecord = false;
    CHECK_FALSE(HudJudgeShot(awp, kTick).hasThreshold);
    awp.hasRecord = true;
    awp.weapon = nullptr;
    CHECK_FALSE(HudJudgeShot(awp, kTick).hasThreshold);
    const HudWeapon* elite = FindHudWeapon(2);
    REQUIRE(elite != nullptr);
    HudShotFacts berettas = Grounded(elite, 0, Record(0.01f, 0.0002f, 0.f), 0.01f);
    berettas.record.mode = 1;
    HudShotGame hand = HudJudgeShot(berettas, kTick);
    CHECK(hand.modeIndex == 0);
    CHECK(hand.hasThreshold);
    CHECK(hand.threshold == GetHudAccuracyThreshold(240.f));
    const HudWeapon* zeus = FindHudWeapon(31);
    REQUIRE(zeus != nullptr);
    CHECK_FALSE(HudJudgeShot(Grounded(zeus, 0, Record(0.01f, 0.0002f, 0.f), 0.01f), kTick).hasThreshold);

    HudShotTracker tracker;
    HudRecoveryInput gun;
    gun.itemDef = 9;
    gun.isCrouched = 0;
    gun.heldItemDef = 9;
    gun.heldModeIndex = 0;
    float unscoped = GetHudAccuracyThreshold(200.f);
    HudShotLimit limit = {true, unscoped};
    for (int tick = 0; tick < 100; tick++) {
        tracker.Update(tick, 50.f, unscoped, true, 1, 0, limit, false, gun);
    }
    HudShotGame speed = Fired(kFrozenAwp, 1, 0.f);
    speed.isJudged = false;
    speed.hasThreshold = true;
    speed.threshold = GetHudAccuracyThreshold(100.f);
    tracker.Update(100, 50.f, unscoped, true, 1, 1, limit, false, gun, &speed);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Moving);
    CHECK(tracker.LatestBurst().threshold == GetHudAccuracyThreshold(100.f));
    speed.hasThreshold = false;
    tracker.Update(200, 50.f, unscoped, true, 1, 1, limit, false, gun, &speed);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Accurate);
    CHECK(tracker.LatestBurst().threshold == unscoped);
    HudShotLimit unknown = {true, unscoped, true};
    speed.hasThreshold = true;
    tracker.Update(300, 50.f, unscoped, true, 1, 1, unknown, false, gun, &speed);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Unknown);
    CHECK(tracker.LatestBurst().isLimitUnknown);
    HudShotGame judged = speed;
    judged.isJudged = true;
    judged.verdict = HudShotVerdict::Accurate;
    tracker.Update(400, 50.f, unscoped, true, 1, 1, unknown, false, gun, &judged);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Accurate);
}

TEST_CASE("Rule P: the hit punch's decay, stepped every half tick") {
    const float one[3] = {1.f, 0.f, 0.f};
    const float none[3] = {};
    double p[3];
    HudPunchValue(one, none, 1.0, p);
    CHECK(p[0] == doctest::Approx(std::exp(-8.0 / 128.0) - 18.0 / 128.0));
    HudPunchValue(one, none, 0.5, p);
    CHECK(p[0] == doctest::Approx((1.0 + std::exp(-8.0 / 128.0) - 18.0 / 128.0) / 2.0));
    HudPunchValue(one, none, -3.0, p);
    CHECK(p[0] == 1.0);
    const float small[3] = {0.03f, 0.f, 0.f};
    HudPunchValue(small, none, 0.0, p);
    CHECK(p[0] == 0.0);
    const float big[3] = {-36.f, 0.f, 27.f};
    HudPunchValue(big, none, kHudPunchMaxSteps + 1.0, p);
    CHECK(p[0] == 0.0);
    HudPunchValue(big, none, std::nan(""), p);
    CHECK(p[0] == 0.0);
    const float velocity[3] = {10.f, 0.f, 0.f};
    HudPunchValue(none, velocity, 1.0, p);
    CHECK(p[0] == doctest::Approx(1.0 / 256.0 * (10.0 + 10.0 * std::exp(-4.5 / 128.0))));
    CHECK(HudConeDegrees(0.0278836228f, 0.002f) == doctest::Approx(1.711696).epsilon(1e-5));
}

TEST_CASE("Rule P: every punch reads 0 within kHudPunchMaxSteps") {
    const float kick[3] = {-90.f, 90.f, 0.f};
    const float velocity[3] = {-2000.f, 2000.f, 0.f};
    double p[3] = {};
    HudPunchValue(kick, velocity, kHudPunchMaxSteps, p);
    CHECK(p[0] == 0.0);
    CHECK(p[1] == 0.0);
}

TEST_CASE("Rule P: punched shots from the corpus, the offset twice the hit punch at the shot") {
    HudShotFacts f = Grounded(&kFrozenP2000, 0, WithExtra(Record(0.0278836228f, 0.002f, 3.f), 0.f, 0.f), 0.0278836228f);
    f.punchStates = 1;
    f.punch[0].angle[0] = -3.5332916f;
    f.punch[0].ticksSinceBase = 0.424021363f;
    HudShotGame game = HudJudgeShot(f, kTick);
    REQUIRE(game.hasPunch);
    CHECK(game.punchDegrees == doctest::Approx(6.464988).epsilon(1e-6));
    CHECK(game.coneDegrees == doctest::Approx(1.711696).epsilon(1e-5));
    CHECK(game.isPunched);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    REQUIRE(game.hasPunchTimes);
    CHECK(game.punchShotTicks == doctest::Approx(0.424021363));
    CHECK(game.punchCleanTicks == doctest::Approx(4.892894).epsilon(1e-5));
    CHECK(game.punchGoneTicks == doctest::Approx(7.369144).epsilon(1e-5));
    CHECK((game.punchCleanTicks - game.punchShotTicks) * kHudPunchTickMs == doctest::Approx(69.826).epsilon(1e-4));

    HudShotFacts head = Grounded(&kFrozenUsp, 1, WithExtra(Record(0.00490026921f, 0.0015f, 0.f), 0.f, 0.f), 0.0049f);
    head.punchStates = 1;
    head.punch[0].angle[0] = -36.f;
    head.punch[0].angle[2] = 27.f;
    head.punch[0].ticksSinceBase = 5.726519f;
    game = HudJudgeShot(head, kTick);
    CHECK(game.punchDegrees == doctest::Approx(33.312565).epsilon(1e-5));
    CHECK(std::fabs(game.punchDegrees - 33.3124733) < 1e-3);
    CHECK(game.isPunched);
    CHECK(game.punchGoneTicks * kHudPunchTickMs == doctest::Approx(375.823).epsilon(1e-5));
    CHECK(game.punchCleanTicks * kHudPunchTickMs == doctest::Approx(365.144).epsilon(1e-5));

    HudShotFacts both =
        Grounded(&kFrozenUsp, 1, WithExtra(Record(0.0149598299f, 0.0015f, 0.f), 0.f, 0.f), 0.0149598299f);
    both.punchStates = 2;
    both.punch[0].angle[0] = -3.0175898f;
    both.punch[0].ticksSinceBase = 2.509556f;
    both.punch[1].angle[0] = -36.917f;
    both.punch[1].angle[2] = -27.f;
    both.punch[1].ticksSinceBase = -1.490444f;
    game = HudJudgeShot(both, kTick);
    CHECK(game.punchDegrees == doctest::Approx(3.160522).epsilon(1e-5));
    CHECK(game.isPunched);
    CHECK(game.punchShotTicks == doctest::Approx(2.509556));
    CHECK(game.punchCleanTicks == doctest::Approx(5.187787).epsilon(1e-5));
    CHECK(game.punchGoneTicks == doctest::Approx(6.674207).epsilon(1e-5));
    both.record.inaccuracy = 0.06f;
    CHECK_FALSE(HudJudgeShot(both, kTick).isPunched);
    CHECK_FALSE(HudJudgeShot(both, kTick).hasPunchTimes);
    CHECK(HudHitPunchTicksUntil(both.punch[0].angle, 100.0) == 0.0);
    const float none[3] = {};
    CHECK(HudHitPunchTicksUntil(none, 0.0) == 0.0);
    head.punch[0].ticksSinceBase = 500.f;
    game = HudJudgeShot(head, kTick);
    CHECK(game.hasPunch);
    CHECK(game.punchDegrees == 0.f);
    CHECK_FALSE(game.isPunched);
}

TEST_CASE("Shot facts: the ticks kept at the network updates, the gun's own penalties and the punch's attack time") {
    HudGameTicks ticks;
    HudGameTick before;
    before.tick = 44278;
    before.isOnGround = 1;
    before.isCrouched = 0;
    before.itemDef = 32;
    before.modeIndex = 0;
    before.hasPenalty = true;
    before.penalty = 0.0278836228f;
    before.hasRecoilIndex = true;
    before.recoilIndex = 3.f;
    before.hasPunch = true;
    before.punchAngle[0] = -3.5332916f;
    before.punchBaseTick = 88558;
    HudGameTick after = before;
    after.tick = 44279;
    after.penalty = 0.0707449988f;
    after.recoilBaseTick = 88558;
    after.recoilBaseInterp = 0.924021363f;
    ticks.Note(before);
    ticks.Note(after);
    HudShotFacts f;
    HudFactsFromTicks(ticks, 44279, &kFrozenP2000, &f);
    CHECK(f.isOnGround == 1);
    CHECK(f.wasOnGround == 1);
    CHECK(f.isCrouched == 0);
    CHECK(f.modeIndex == 0);
    CHECK(f.penaltyBefore == 0.0278836228f);
    CHECK(f.hasRecoilIndexBefore);
    CHECK(f.recoilIndexBefore == 3.f);
    REQUIRE(f.punchStates == 1);
    CHECK(f.punch[0].ticksSinceBase == doctest::Approx(0.424021363).epsilon(1e-6));

    after.punchAngle[0] = -10.f;
    after.punchBaseTick = 88560;
    ticks.Note(after);
    before.itemDef = 42;
    ticks.Note(before);
    HudFactsFromTicks(ticks, 44279, &kFrozenP2000, &f);
    CHECK(f.punchStates == 2);
    CHECK(f.punch[1].ticksSinceBase == doctest::Approx(-0.575978637).epsilon(1e-6));
    CHECK_FALSE(f.hasPenaltyBefore);
    CHECK_FALSE(f.hasRecoilIndexBefore);
    HudFactsFromTicks(ticks, 44300, &kFrozenP2000, &f);
    CHECK(f.isOnGround == -1);
    CHECK(f.wasOnGround == -1);
    CHECK(f.punchStates == 0);
    HudGameTick late = after;
    late.tick = 44279 + kHudGameTicks;
    ticks.Note(late);
    CHECK(ticks.At(44279) == nullptr);
    CHECK(ticks.At(44279 + kHudGameTicks) != nullptr);
}

static HudGameTick HitPunchState(int tick, int32_t base, float pitch) {
    HudGameTick t;
    t.tick = tick;
    t.hasPunch = true;
    t.punchAngle[0] = pitch;
    t.punchBaseTick = base;
    return t;
}

static void NoteSteadyHitPunch(HudGameTicks* ticks, int from, int to, int32_t base) {
    for (int tick = from; tick <= to; tick++) {
        ticks->Note(HitPunchState(tick, base, 0.f));
    }
}

TEST_CASE("Hit punch time: how long a hit's aim punch moves the bullets, the ms over its mark on the graph") {
    const float ak[3] = {-0.537f, 0.f, 0.f};
    CHECK(HudHitPunchMs(ak) == 42);
    const float body[3] = {-3.5332916f, 0.f, 0.f};
    CHECK(HudHitPunchMs(body) == 131);
    const float head[3] = {-36.f, 0.f, 27.f};
    CHECK(HudHitPunchMs(head) == 391);
    const float none[3] = {};
    CHECK(HudHitPunchMs(none) == 0);

    CHECK(kHudHitPunchBefore[0] == 2);
    CHECK(kHudHitPunchBefore[1] == 1);
    HudGameTicks ticks;
    NoteSteadyHitPunch(&ticks, 990, 1000, 1800);
    CHECK(HudHitPunchMsAt(ticks, 1000) == 0);
    ticks.Note(HitPunchState(998, 1990, ak[0]));
    NoteSteadyHitPunch(&ticks, 999, 1000, 1990);
    CHECK(HudHitPunchMsAt(ticks, 1000) == 42);
    ticks.Note(HitPunchState(999, 1994, body[0]));
    int kickBefore = -1;
    CHECK(HudHitPunchMsAt(ticks, 1000, &kickBefore) == 42);
    CHECK(kickBefore == 2);
    CHECK(HudHitImpactBack(kickBefore) == 1);
    NoteSteadyHitPunch(&ticks, 990, 998, 1800);
    CHECK(HudHitPunchMsAt(ticks, 1000, &kickBefore) == 131);
    CHECK(kickBefore == 1);
    CHECK(HudHitImpactBack(kickBefore) == 0);
    NoteSteadyHitPunch(&ticks, 990, 1000, 1800);
    ticks.Note(HitPunchState(1000, 1999, body[0]));
    CHECK(HudHitPunchMsAt(ticks, 1000, &kickBefore) == 0);
    CHECK(kickBefore == 0);
    CHECK(HudHitImpactBack(kickBefore) == 1);
    NoteSteadyHitPunch(&ticks, 990, 1000, 1800);
    NoteSteadyHitPunch(&ticks, 997, 1000, 1997);
    CHECK(HudHitPunchMsAt(ticks, 1000) == 0);
    NoteSteadyHitPunch(&ticks, 990, 997, 1800);
    NoteSteadyHitPunch(&ticks, 998, 1000, 0);
    CHECK(HudHitPunchMsAt(ticks, 1000) == 0);
}

TEST_CASE("Hit punch time: 0 when the ticks read cover the kick and show no change, -1 when they don't cover it") {
    const float ak[3] = {-0.537f, 0.f, 0.f};
    HudGameTicks gaps;
    gaps.Note(HitPunchState(994, 3000, 0.f));
    gaps.Note(HitPunchState(1000, 3010, ak[0]));
    CHECK(HudHitPunchMsAt(gaps, 1000) == 42);
    gaps.Note(HitPunchState(1000, 3000, 0.f));
    CHECK(HudHitPunchMsAt(gaps, 1000) == 0);
    HudGameTicks far;
    far.Note(HitPunchState(993, 3000, 0.f));
    far.Note(HitPunchState(1000, 3010, ak[0]));
    CHECK(HudHitPunchMsAt(far, 1000) == -1);
    HudGameTicks early;
    NoteSteadyHitPunch(&early, 990, 998, 3000);
    CHECK(HudHitPunchMsAt(early, 1000) == -1);
    CHECK(HudHitPunchMsAt(HudGameTicks(), 1000) == -1);
}

TEST_CASE("Rule F: a landing since, with the penalty still over the line, makes a burst's first shot RECOVERING") {
    HudRecoveryClock clock;
    Note(clock, 60, 100, Held(0, 4, 0));
    Note(clock, 101, 200, Held(1, 4, 0));
    HudShotGame shot = Fired(kFrozenGlock, 0, 0.05f);
    HudFreshPenalty fresh;
    HudBurstStart start = clock.Shot(110, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(start == HudBurstStart::Unknown);
    CHECK(fresh.isTested);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Landed);
    CHECK(fresh.ticks == 9);
    CHECK(fresh.reference == doctest::Approx(0.056));
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, start, fresh) == HudShotVerdict::Recovering);
    CHECK(HudFreshVerdict(HudShotVerdict::Moving, start, fresh) == HudShotVerdict::Moving);
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, HudBurstStart::Continues, fresh) == HudShotVerdict::Accurate);

    HudRecoveryClock later;
    Note(later, 0, 100, Held(0, 4, 0));
    Note(later, 101, 400, Held(1, 4, 0));
    later.Shot(140, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.ticks == 39);
    HudRecoveryClock edge;
    Note(edge, 0, 100, Held(0, 4, 0));
    Note(edge, 101, 400, Held(1, 4, 0));
    edge.Shot(101 + kHudFreshEventWindowTicks, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.ticks == kHudFreshEventWindowTicks);
    HudRecoveryClock past;
    Note(past, 0, 100, Held(0, 4, 0));
    Note(past, 101, 400, Held(1, 4, 0));
    past.Shot(102 + kHudFreshEventWindowTicks, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);
    // At 128 ticks, a CS:GO demo's rate, the window is twice the ticks: still 4 s.
    HudRecoveryClock fast;
    Note(fast, 0, 100, Held(0, 4, 0));
    Note(fast, 101, 450, Held(1, 4, 0));
    fast.Shot(401, &kFrozenGlock, 0, 1, 1.f / 128.f, &shot, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.ticks == 300);
    // A CS:GO demo with a snapshot every other tick: the landing lies between two snapshots.
    for (int snapshotTicks : {1, 2}) {
        HudRecoveryClock everyOther;
        everyOther.SetSnapshotTicks(snapshotTicks);
        for (int tick = 0; tick <= 450; tick += 2) {
            everyOther.Note(tick, Held(tick >= 102 ? 1 : 0, 4, 0));
        }
        everyOther.Shot(400, &kFrozenGlock, 0, 1, 1.f / 128.f, &shot, &fresh);
        CHECK(fresh.isFresh == (snapshotTicks == 2));
        if (snapshotTicks == 2) {
            CHECK(fresh.cause == HudFreshCause::Landed);
            CHECK(fresh.ticks == 298);
        }
    }

    HudRecoveryClock small;
    Note(small, 60, 100, Held(0, 4, 0));
    Note(small, 101, 200, Held(1, 4, 0));
    HudShotGame recovered = Fired(kFrozenGlock, 0, 0.0055f);
    small.Shot(110, &kFrozenGlock, 0, 1, kTick, &recovered, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);
    CHECK(fresh.excess == doctest::Approx(0.0055).epsilon(1e-4));

    HudShotGame unknown = shot;
    unknown.hasPenalty = false;
    HudRecoveryClock blind;
    Note(blind, 60, 100, Held(0, 4, 0));
    Note(blind, 101, 200, Held(1, 4, 0));
    blind.Shot(110, &kFrozenGlock, 0, 1, kTick, &unknown, &fresh);
    CHECK_FALSE(fresh.isTested);
}

TEST_CASE("Rule F: a draw and a scope change are causes, the latest pending one; a crouch isn't") {
    HudShotGame shot = Fired(kFrozenGlock, 0, 0.05f);
    HudFreshPenalty fresh;
    HudRecoveryClock drew;
    Note(drew, 60, 104, Held(1, 42, 0));
    Note(drew, 105, 200, Held(1, 4, 0));
    drew.Shot(110, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Drew);
    CHECK(fresh.ticks == 5);

    HudRecoveryClock both;
    Note(both, 60, 99, Held(0, 42, 0));
    Note(both, 100, 104, Held(1, 42, 0));
    Note(both, 105, 200, Held(1, 4, 0));
    both.Shot(110, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.cause == HudFreshCause::Drew);
    HudRecoveryClock tie;
    Note(tie, 60, 104, Held(0, 42, 0));
    Note(tie, 105, 200, Held(1, 4, 0));
    tie.Shot(110, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.cause == HudFreshCause::Drew);

    HudShotGame awpShot = Fired(kFrozenAwp, 1, 0.04f);
    HudRecoveryClock awp;
    Note(awp, 60, 104, Held(1, 9, 0));
    Note(awp, 105, 119, Held(1, 9, 1));
    Note(awp, 120, 200, Held(1, 9, 0));
    awp.Shot(120, &kFrozenAwp, 0, 1, kTick, &awpShot, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Scoped);
    CHECK(fresh.ticks == 15);
    HudRecoveryClock still;
    Note(still, 0, 119, Held(1, 9, 1));
    Note(still, 120, 200, Held(1, 9, 0));
    still.Shot(120, &kFrozenAwp, 0, 1, kTick, &awpShot, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);

    HudRecoveryClock crouch;
    Note(crouch, 60, 104, Held(1, 4, 0, 0));
    Note(crouch, 105, 200, Held(1, 4, 0, 1));
    crouch.Shot(110, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK_FALSE(fresh.isFresh);
    HudRecoveryClock blind;
    Note(blind, 60, 104, Held(1, 0, -1));
    Note(blind, 105, 200, Held(1, 4, 0));
    blind.Shot(110, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK_FALSE(fresh.isFresh);
    HudRecoveryClock old;
    HudTickState standing;
    standing.isCrouched = 0;
    for (int tick = 60; tick <= 200; tick++) {
        old.Note(tick, standing);
    }
    old.Shot(110, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK_FALSE(fresh.isFresh);

    HudRecoveryClock gap;
    Note(gap, 60, 100, Held(0, 4, 0));
    Note(gap, 103, 200, Held(1, 4, 0));
    gap.Shot(110, &kFrozenGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);
}

TEST_CASE("Rule F with the gun's mode unreadable: no cause it can't see (finding 51)") {
    CHECK(HudIsGameModeKnown(&kFrozenAwp, 1, -1));
    CHECK(HudIsGameModeKnown(&kFrozenAwp, -1, 1));
    CHECK_FALSE(HudIsGameModeKnown(&kFrozenAwp, -1, -1));
    CHECK_FALSE(HudIsGameModeKnown(&kFrozenUsp, -1, 0));
    CHECK_FALSE(HudIsGameModeKnown(&kFrozenGlock, -1, -1));
    CHECK(HudIsGameModeKnown(&kFrozenTec9, -1, -1));
    CHECK(HudIsGameModeKnown(&kFrozenP90, -1, -1));
    CHECK(HudIsGameModeKnown(&kFrozenElite, -1, -1));
    CHECK(HudIsGameModeKnown(nullptr, -1, -1));
    CHECK(HudModeChangeLeavesPenalty(kFrozenAwp, 1));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kFrozenAwp, 0));
    CHECK(HudModeChangeLeavesPenalty(kFrozenAug, 1));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kFrozenUsp, 1));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kFrozenUsp, 0));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kFrozenGlock, 1));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kFrozenTec9, 0));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kFrozenElite, 1));

    HudFreshPenalty fresh;
    HudShotGame usp = Fired(kFrozenUsp, 1, 0.05f);
    HudRecoveryClock silenced;
    Note(silenced, 60, 200, Held(1, 61, -1));
    HudBurstStart start = silenced.Shot(110, &kFrozenUsp, 1, 1, kTick, &usp, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, start, fresh) == HudShotVerdict::Accurate);
    HudRecoveryClock landed;
    Note(landed, 60, 100, Held(0, 61, -1));
    Note(landed, 101, 200, Held(1, 61, -1));
    landed.Shot(110, &kFrozenUsp, 1, 1, kTick, &usp, &fresh);
    CHECK(fresh.cause == HudFreshCause::Landed);
    CHECK(fresh.ticks == 9);
    HudRecoveryClock drew;
    Note(drew, 60, 104, Held(1, 42, -1));
    Note(drew, 105, 200, Held(1, 61, -1));
    drew.Shot(110, &kFrozenUsp, 1, 1, kTick, &usp, &fresh);
    CHECK(fresh.cause == HudFreshCause::Drew);
    CHECK(fresh.ticks == 5);

    HudShotGame aug = Fired(kFrozenAug, 1, 0.05f);
    HudRecoveryClock augLanded;
    Note(augLanded, 60, 100, Held(0, 8, -1));
    Note(augLanded, 101, 200, Held(1, 8, -1));
    start = augLanded.Shot(110, &kFrozenAug, 1, 1, kTick, &aug, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    CHECK(fresh.ticks == -1);
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, start, fresh) == HudShotVerdict::Recovering);
    HudRecoveryClock augDrew;
    Note(augDrew, 60, 104, Held(1, 42, -1));
    Note(augDrew, 105, 200, Held(1, 8, -1));
    augDrew.Shot(110, &kFrozenAug, 1, 1, kTick, &aug, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    HudRecoveryClock augNow;
    Note(augNow, 60, 109, Held(0, 8, -1));
    Note(augNow, 110, 200, Held(1, 8, -1));
    augNow.Shot(110, &kFrozenAug, 1, 1, kTick, &aug, &fresh);
    CHECK(fresh.cause == HudFreshCause::Landed);
    CHECK(fresh.ticks == 0);
    HudRecoveryClock augNone;
    Note(augNone, 60, 200, Held(1, 8, -1));
    start = augNone.Shot(110, &kFrozenAug, 1, 1, kTick, &aug, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK(fresh.isUnknown);
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, start, fresh) == HudShotVerdict::Unknown);
    CHECK(HudFreshVerdict(HudShotVerdict::Moving, start, fresh) == HudShotVerdict::Moving);
    HudShotGame augUnscoped = Fired(kFrozenAug, 0, 0.05f);
    HudRecoveryClock augOut;
    Note(augOut, 60, 200, Held(1, 8, -1));
    augOut.Shot(110, &kFrozenAug, 0, 1, kTick, &augUnscoped, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);
    HudRecoveryClock augSeen;
    Note(augSeen, 60, 200, Held(1, 8, 1));
    augSeen.Shot(110, &kFrozenAug, 1, 1, kTick, &aug, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);

    HudShotGame scoped = Fired(kFrozenAwp, 1, 0.001f);
    HudShotGame over = Fired(kFrozenAwp, 1, 0.006f);
    HudRecoveryClock awp;
    Note(awp, 0, 300, Held(1, 9, -1));
    awp.Shot(50, &kFrozenAwp, 1, 1, kTick, &scoped, &fresh);
    start = awp.Shot(150, &kFrozenAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    CHECK(fresh.ticks == -1);
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, start, fresh) == HudShotVerdict::Recovering);
    HudRecoveryClock awpGap;
    Note(awpGap, 0, 100, Held(1, 9, 0));
    Note(awpGap, 104, 300, Held(1, 9, 1));
    awpGap.Shot(50, &kFrozenAwp, 1, 1, kTick, &scoped, &fresh);
    awpGap.Shot(150, &kFrozenAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    HudRecoveryClock awpSparse;
    for (int t = 0; t <= 300; t += 3) {
        awpSparse.Note(t, Held(1, 9, t < 105 ? 0 : 1));
    }
    awpSparse.Shot(50, &kFrozenAwp, 1, 1, kTick, &scoped, &fresh);
    awpSparse.Shot(150, &kFrozenAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    HudRecoveryClock awpLate;
    Note(awpLate, 0, 100, Held(1, 9, 0));
    Note(awpLate, 104, 119, Held(0, 9, 1));
    Note(awpLate, 120, 300, Held(1, 9, 1));
    awpLate.Shot(50, &kFrozenAwp, 1, 1, kTick, &scoped, &fresh);
    awpLate.Shot(150, &kFrozenAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.cause == HudFreshCause::Landed);
    CHECK(fresh.ticks == 30);
    HudRecoveryClock awpEarly;
    Note(awpEarly, 0, 89, Held(0, 9, 0));
    Note(awpEarly, 90, 100, Held(1, 9, 0));
    Note(awpEarly, 104, 300, Held(1, 9, 1));
    awpEarly.Shot(50, &kFrozenAwp, 1, 1, kTick, &scoped, &fresh);
    awpEarly.Shot(150, &kFrozenAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    HudRecoveryClock augFirst;
    Note(augFirst, 100, 200, Held(1, 8, 1));
    augFirst.Shot(110, &kFrozenAug, 1, 1, kTick, &aug, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);
    HudRecoveryClock uspGap;
    Note(uspGap, 60, 100, Held(1, 61, 1));
    Note(uspGap, 104, 200, Held(1, 61, 1));
    uspGap.Shot(110, &kFrozenUsp, 1, 1, kTick, &usp, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);

    HudShotGame within = Fired(kFrozenAwp, 1, 0.003f);
    HudRecoveryClock awpWithin;
    Note(awpWithin, 0, 300, Held(1, 9, -1));
    awpWithin.Shot(50, &kFrozenAwp, 1, 1, kTick, &scoped, &fresh);
    awpWithin.Shot(150, &kFrozenAwp, 1, 1, kTick, &within, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);
}

TEST_CASE("Rule F: against what the shot before added, and only events since it, when it was the same gun") {
    HudRecoveryClock clock;
    Note(clock, 0, 84, Held(1, 4, 0));
    Note(clock, 85, 85, Held(0, 4, 0));
    Note(clock, 86, 200, Held(1, 4, 0));
    HudShotGame first = Fired(kFrozenGlock, 0, 0.001f);
    HudFreshPenalty fresh;
    clock.Shot(50, &kFrozenGlock, 0, 1, kTick, &first, &fresh);
    HudShotGame next = Fired(kFrozenGlock, 0, 0.007f);
    HudBurstStart start = clock.Shot(90, &kFrozenGlock, 0, 1, kTick, &next, &fresh);
    CHECK(start == HudBurstStart::Starts);
    CHECK(fresh.reference == doctest::Approx(0.057).epsilon(1e-4));
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Landed);
    CHECK(fresh.ticks == 4);

    HudRecoveryClock spray;
    Note(spray, 0, 84, Held(1, 4, 0));
    Note(spray, 85, 85, Held(0, 4, 0));
    Note(spray, 86, 200, Held(1, 4, 0));
    HudShotGame sprayed = Fired(kFrozenGlock, 0, 0.1f);
    spray.Shot(50, &kFrozenGlock, 0, 1, kTick, &sprayed, &fresh);
    spray.Shot(90, &kFrozenGlock, 0, 1, kTick, &next, &fresh);
    CHECK_FALSE(fresh.isFresh);

    HudRecoveryClock before;
    Note(before, 0, 44, Held(0, 4, 0));
    Note(before, 45, 200, Held(1, 4, 0));
    before.Shot(50, &kFrozenGlock, 0, 1, kTick, &first, &fresh);
    before.Shot(56, &kFrozenGlock, 0, 1, kTick, &next, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);
    HudRecoveryClock switched;
    Note(switched, 0, 44, Held(0, 61, 1));
    Note(switched, 45, 200, Held(1, 4, 0));
    HudShotGame usp = Fired(kFrozenUsp, 1, 0.001f);
    switched.Shot(40, &kFrozenUsp, 1, 1, kTick, &usp, &fresh);
    switched.Shot(56, &kFrozenGlock, 0, 1, kTick, &next, &fresh);
    CHECK(fresh.reference == doctest::Approx(0.056));
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Drew);

    HudShotGame scoped = Fired(kFrozenAwp, 1, 0.001f);
    double added = 0.0;
    REQUIRE(HudPenaltyAdded(scoped, &added));
    CHECK(added == doctest::Approx(0.001 + 0.05385).epsilon(1e-4));
    HudShotGame tap = Fired(kFrozenGlock, 0, 0.001f);
    REQUIRE(HudPenaltyAdded(tap, &added));
    CHECK(added == doctest::Approx(0.057).epsilon(1e-4));
    tap.hasPenalty = false;
    CHECK_FALSE(HudPenaltyAdded(tap, &added));
    HudRecoveryClock awp;
    Note(awp, 0, 99, Held(1, 9, 1));
    Note(awp, 100, 109, Held(0, 9, 0));
    Note(awp, 110, 300, Held(1, 9, 1));
    awp.Shot(50, &kFrozenAwp, 1, 1, kTick, &scoped, &fresh);
    HudShotGame again = Fired(kFrozenAwp, 1, 0.003f);
    awp.Shot(150, &kFrozenAwp, 1, 1, kTick, &again, &fresh);
    CHECK(fresh.reference == doctest::Approx(0.05485).epsilon(1e-4));
    CHECK_FALSE(fresh.isFresh);
    HudRecoveryClock more;
    Note(more, 0, 99, Held(1, 9, 1));
    Note(more, 100, 109, Held(0, 9, 0));
    Note(more, 110, 300, Held(1, 9, 1));
    more.Shot(50, &kFrozenAwp, 1, 1, kTick, &scoped, &fresh);
    HudShotGame over = Fired(kFrozenAwp, 1, 0.006f);
    more.Shot(150, &kFrozenAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Scoped);
    CHECK(fresh.ticks == 40);
}

TEST_CASE("Tracker: the game's record decides the verdict, RECOVERING for a fresh burst's first shot") {
    HudShotTracker tracker;
    HudRecoveryInput ak;
    ak.itemDef = 7;
    ak.isCrouched = 0;
    ak.heldItemDef = 7;
    ak.heldModeIndex = 0;
    float threshold = GetHudAccuracyThreshold(215.f);
    HudShotLimit limit = {true, threshold};
    for (int tick = 900; tick < 1000; tick++) {
        tracker.Update(tick, 240.f, threshold, true, 0, 0, limit, false, ak);
    }
    for (int tick = 1000; tick < 1010; tick++) {
        tracker.Update(tick, 0.f, threshold, true, 1, 0, limit, false, ak);
    }
    const HudWeapon* row = FindHudWeapon(7);
    REQUIRE(row != nullptr);
    HudShotGame landed = Fired(*row, 0, 0.1f);
    landed.hasPunch = true;
    landed.punchDegrees = 2.5f;
    landed.coneDegrees = 0.4f;
    landed.isPunched = true;
    tracker.Update(1010, 0.f, threshold, true, 1, 1, limit, false, ak, &landed);
    const HudBurst& shot = tracker.LatestBurst();
    CHECK(shot.verdict == HudShotVerdict::Recovering);
    CHECK(shot.isFromRecord);
    CHECK(shot.freshCause == HudFreshCause::Landed);
    CHECK(shot.freshTicks == 10);
    CHECK(shot.ticksAccurateBefore == 10);
    CHECK(shot.isPunched);
    CHECK(shot.punchDegrees == 2.5f);
    CHECK(tracker.Marker(tracker.MarkerCount() - 1).verdict == HudShotVerdict::Recovering);
    CHECK(tracker.LastAdded().verdict == HudShotVerdict::Recovering);
    CHECK(tracker.LastAdded().freshTicks == 10);
    char text[48];
    HudFormatShotTiming(shot, kTick, text, sizeof(text));
    CHECK(std::string(text) == "landed 156 ms before");
    HudShotGame spray = Fired(*row, 0, 0.2f);
    tracker.Update(1011, 0.f, threshold, true, 1, 0, limit, false, ak);
    tracker.Update(1016, 0.f, threshold, true, 1, 1, limit, false, ak, &spray);
    CHECK(tracker.LatestBurst().burstShots == 2);
    CHECK(tracker.Marker(tracker.MarkerCount() - 1).verdict == HudShotVerdict::Accurate);
    CHECK(tracker.LastAdded().verdict == HudShotVerdict::Accurate);
    for (int tick = 1017; tick < 1060; tick++) {
        tracker.Update(tick, 0.f, threshold, true, 1, 0, limit, false, ak);
    }
    CHECK(tracker.LatestBurst().ticksUntilAccurate == kHudTimingUnknown);

    HudShotTracker crouching;
    HudShotGame clean = Fired(*row, 0, 0.f);
    for (int tick = 0; tick < 100; tick++) {
        crouching.Update(tick, threshold, threshold, true, 1, 0, limit, false, ak);
    }
    crouching.Update(100, threshold, threshold, true, 1, 1, limit, false, ak, &clean);
    CHECK(crouching.LatestBurst().verdict == HudShotVerdict::Accurate);
    CHECK(crouching.LatestBurst().ticksAccurateBefore == -1);
    HudFormatShotTiming(crouching.LatestBurst(), kTick, text, sizeof(text));
    CHECK(std::string(text).empty());
    HudShotGame term = clean;
    term.verdict = HudShotVerdict::Moving;
    crouching.Update(200, 10.f, threshold, true, 1, 1, limit, false, ak, &term);
    CHECK(crouching.LatestBurst().verdict == HudShotVerdict::Moving);
    HudShotGame speed = clean;
    speed.isJudged = false;
    crouching.Update(300, threshold, threshold, true, 1, 1, limit, false, ak, &speed);
    CHECK(crouching.LatestBurst().verdict == HudShotVerdict::Borderline);
    CHECK_FALSE(crouching.LatestBurst().isFromRecord);
}

TEST_CASE("Timing text: what put the fresh penalty on a recovering shot") {
    HudBurst s;
    s.hasShot = true;
    s.verdict = HudShotVerdict::Recovering;
    s.freshCause = HudFreshCause::Drew;
    s.freshTicks = 2;
    char text[48];
    HudFormatShotTiming(s, kTick, text, sizeof(text));
    CHECK(std::string(text) == "drew 31 ms before");
    s.freshCause = HudFreshCause::Scoped;
    s.freshTicks = 0;
    HudFormatShotTiming(s, kTick, text, sizeof(text));
    CHECK(std::string(text) == "scoped just before");
    s.freshCause = HudFreshCause::Landed;
    s.freshTicks = 64;
    HudFormatShotTiming(s, kTick, text, sizeof(text));
    CHECK(std::string(text) == "landed 1.0 s before");
    s.freshCause = HudFreshCause::None;
    HudFormatShotTiming(s, kTick, text, sizeof(text));
    CHECK(std::string(text).empty());
    s.freshCause = HudFreshCause::Unknown;
    s.freshTicks = -1;
    HudFormatShotTiming(s, kTick, text, sizeof(text));
    CHECK(std::string(text).empty());
    CHECK(std::string(HudFreshCauseName(HudFreshCause::Unknown)) == "unknown");
    CHECK(std::string(HudShotVerdictName(HudShotVerdict::Recovering)) == "recovering");
    CHECK(std::string(HudFreshCauseName(HudFreshCause::Landed)) == "landing");
    CHECK(std::string(HudFreshCauseVerb(HudFreshCause::Landed)) == "landed");
    CHECK(HudIsBadShot(HudShotVerdict::Recovering));
    CHECK_FALSE(HudIsBadShot(HudShotVerdict::Accurate));
}

TEST_CASE("Tally: a recovering first shot counts, and not as accurate") {
    HudFirstShotTally tally;
    for (int tick = 0; tick <= 400; tick++) {
        tally.Watch(tick, 1);
    }
    tally.Record(1, 100, 1, HudShotVerdict::Accurate, true, HudBurstStart::Starts, 33);
    tally.Record(1, 200, 1, HudShotVerdict::Recovering, true, HudBurstStart::Starts, 33);
    tally.Record(1, 300, 1, HudShotVerdict::Borderline, true, HudBurstStart::Starts, 33);
    HudFirstShotCounts counts = tally.Count(1, 400, 1, false);
    CHECK(counts.roundTotal == 2);
    CHECK(counts.roundAccurate == 1);
    CHECK(counts.recentCount == 3);
    CHECK(counts.recent[1] == HudShotVerdict::Recovering);
}

namespace {

HudFileRecord Ak(float speed, int ground = 1, int shots = 0, uint16_t pawn = 104) {
    HudFileRecord r;
    r.isPresent = true;
    r.isAlive = true;
    r.hasVelocity = true;
    r.hasButtons = true;
    r.vx = speed;
    r.itemDef = 7;
    r.pawnIndex = pawn;
    r.isOnGround = ground;
    r.isScoped = 0;
    r.weaponMode = 0;
    r.isCrouched = 0;
    r.shots = shots;
    return r;
}

TestShot Shot(uint32_t player, int tick, float inaccuracy, float before, float after, uint16_t flags = 0) {
    TestShot s = {player, tick, 7, flags, {}};
    float nan = std::nanf("");
    for (float& v : s.values) {
        v = nan;
    }
    s.values[0] = inaccuracy;
    s.values[1] = 0.0006f;
    s.values[2] = 0.f;
    s.values[5] = before;
    s.values[6] = after;
    return s;
}

}  // namespace

TEST_CASE("History file v5: the shot table read whole; versions before it and files without it still read") {
    const float nan = std::nanf("");
    std::vector<TestPlayer> players = {{76561197960690195ULL, 3, "", {}}, {0, 7, "", {}}};
    for (int t = 0; t < 40; t++) {
        players[0].records.push_back(Ak(0.f, 1, t == 10 ? 1 : 0));
        players[1].records.push_back(Ak(0.f, 1, t == 10 || t == 20 ? 1 : 0, 200));
    }
    std::vector<TestShot> shots = {Shot(0, 1010, 0.00641f, 0.00641f, 0.01421f, 4), Shot(1, 1010, 0.2f, 0.1f, nan, 1),
                                   Shot(1, 1020, 0.05f, 0.05f, 0.06f, 2)};
    const float punch[4] = {-3.5f, 0.f, 0.f, 0.42f};
    for (int i = 0; i < 4; i++) {
        shots[0].values[7 + i] = punch[i];
        shots[0].values[11 + i] = punch[i];
    }
    shots[1].values[2] = 1.5f;
    shots[1].values[3] = 0.1f;
    shots[1].values[4] = 0.f;
    std::string path = WriteTestFile("hud_test_v5.hudhist", TestFileBytes(1000, 40, players, shots, {}, 5));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK(file.Version() == 5u);
    REQUIRE(file.HasShotTable());
    REQUIRE(file.Shots().size() == 3);
    int count = 0;
    const HudFileShot* shot = file.ShotAt(0, 1010, &count);
    REQUIRE(shot != nullptr);
    CHECK(count == 1);
    CHECK(shot->itemDef == 7);
    CHECK(shot->record.inaccuracy == 0.00641f);
    CHECK_FALSE(shot->record.hasExtra);
    CHECK(shot->hasPenaltyBefore);
    CHECK(shot->penaltyAfter == 0.01421f);
    CHECK(shot->hasRecoilIndexBefore);
    CHECK(shot->recoilIndexBefore == 0.f);
    CHECK(shot->hasPunchBefore);
    CHECK(shot->punchBefore.angle[0] == -3.5f);
    CHECK(shot->punchBefore.ticksSinceBase == 0.42f);
    const HudFileShot* other = file.ShotAt(1, 1010);
    REQUIRE(other != nullptr);
    CHECK(other->record.hasExtra);
    CHECK(other->record.inaccuracyMove == 0.1f);
    CHECK_FALSE(other->hasPenaltyAfter);
    CHECK(other->hasRecoilIndexBefore);
    CHECK(other->recoilIndexBefore == 1.5f);
    CHECK_FALSE(other->hasPunchBefore);
    CHECK(file.ShotAt(1, 1020)->isShooterDying);
    CHECK(file.ShotAt(1, 1020)->record.mode == 0);
    CHECK(file.ShotAt(1, 1010)->record.mode == 0);
    CHECK(file.ShotAt(0, 1010)->record.mode == 1);
    CHECK(file.ShotAt(0, 1010)->hitsEnemy == -1);
    CHECK(file.ShotAt(0, 1020) == nullptr);
    CHECK(file.ShotAt(1, 1011) == nullptr);
    file.Close();

    std::vector<uint8_t> bytes = TestFileBytes(1000, 40, players, shots, {}, 5);
    bytes.resize(bytes.size() - 1);
    path = WriteTestFile("hud_test_v5_cut.hudhist", bytes);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "cut short in its shot table");
    std::vector<TestShot> outside = shots;
    outside[2].tick = 2000;
    path = WriteTestFile("hud_test_v5_out.hudhist", TestFileBytes(1000, 40, players, outside, {}, 5));
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "shot table out of range");
    path = WriteTestFile("hud_test_v5_none.hudhist", TestFileBytes(1000, 40, players, {}, {}, 5));
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK_FALSE(file.HasShotTable());
    path = WriteTestFile("hud_test_v4.hudhist", TestFileBytes(1000, 40, players, {}, {}, 4));
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK(file.Version() == 4u);
    CHECK_FALSE(file.HasShotTable());
    CHECK(file.ShotAt(0, 1010) == nullptr);
    file.Close();
    for (const char* name : {"hud_test_v5.hudhist", "hud_test_v5_cut.hudhist", "hud_test_v5_out.hudhist",
                             "hud_test_v5_none.hudhist", "hud_test_v4.hudhist"}) {
        std::remove((std::string(getenv("TEMP") != nullptr ? getenv("TEMP") : ".") + "/" + name).c_str());
    }
}

TEST_CASE("File shot: the facts from the table and the records of the shot's tick and the one before") {
    HudFileShot shot;
    shot.itemDef = 9;
    shot.record = WithExtra(Record(0.00350780878f, 0.0002f, 0.f), 0.f, 0.f);
    shot.hasPenaltyBefore = true;
    shot.penaltyBefore = 0.00350780878f;
    HudFileRecord before;
    before.isPresent = true;
    before.isAlive = true;
    before.itemDef = 9;
    before.isOnGround = 1;
    before.isScoped = 1;
    before.weaponMode = 1;
    before.isCrouched = 0;
    HudFileRecord at = before;
    at.isScoped = 0;
    at.weaponMode = 0;
    HudShotGame game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.modeIndex == 1);
    CHECK(game.base == FindHudWeapon(9)->inaccuracy.stand[1]);

    shot.isShooterDying = true;
    at.isOnGround = 0;
    at.isAlive = false;
    game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    shot.isShooterDying = false;
    game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.verdict == HudShotVerdict::InAir);

    shot.isShooterDying = false;
    at.isOnGround = 1;
    shot.hasPunchBefore = true;
    shot.punchBefore.angle[0] = -3.0175898f;
    shot.punchBefore.ticksSinceBase = 2.509556f;
    shot.hasPunchAfter = true;
    shot.punchAfter = shot.punchBefore;
    game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.punchDegrees == doctest::Approx(3.160522).epsilon(1e-5));
    shot.punchAfter.angle[0] = -36.917f;
    shot.punchAfter.ticksSinceBase = -1.490444f;
    game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.punchDegrees == doctest::Approx(3.160522).epsilon(1e-5));
    shot.hasPunchBefore = false;
    game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.punchDegrees == doctest::Approx(2.0 * 36.917).epsilon(1e-5));
}

TEST_CASE("Shot index and restore with the shot table: the game's verdicts, RECOVERING, death-tick shots") {
    const float nan = std::nanf("");
    float threshold = GetHudAccuracyThreshold(215.f);
    std::vector<TestPlayer> players = {{76561197960690195ULL, 3, "", {}}};
    std::vector<TestShot> shots;
    const int first = 1000;
    for (int t = first; t < first + 500; t++) {
        HudFileRecord r = Ak(t < 1050 ? 240.f : t >= 1150 && t <= 1200 ? threshold : 0.f, t < 1050 ? 0 : 1);
        if (t == 1060 || t == 1200 || t == 1400) {
            r.shots = 1;
        }
        if (t >= 1150 && t <= 1200) {
            r.isCrouched = 1;
        }
        if (t >= 1400) {
            r.isAlive = false;
            r.vx = 250.f;
            r.isOnGround = 0;
        }
        players[0].records.push_back(r);
    }
    shots.push_back(Shot(0, 1060, 0.10641f, 0.10641f, 0.11421f));
    shots.push_back(Shot(0, 1200, 0.00481f, 0.00481f, 0.01261f));
    TestShot dying = Shot(0, 1400, 0.00641f, 0.00641f, nan, 2);
    shots.push_back(dying);
    std::string path = WriteTestFile("hud_test_v5_index.hudhist", TestFileBytes(first, 500, players, shots, {}, 5));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));
    std::vector<HudIndexedBurst> bursts;
    REQUIRE(HudIndexBursts(file, 0, &bursts));
    REQUIRE(bursts.size() == 3);
    CHECK(bursts[0].tick == 1060);
    CHECK(bursts[0].verdict == HudShotVerdict::Recovering);
    CHECK(bursts[0].isFromRecord);
    CHECK(bursts[0].freshCause == HudFreshCause::Landed);
    CHECK(bursts[0].freshTicks == 10);
    CHECK(bursts[1].tick == 1200);
    CHECK(bursts[1].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[2].tick == 1400);
    CHECK(bursts[2].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[2].speed == 0.f);

    HudRestoreRequest request;
    request.tick = 1100;
    request.player = 76561197960690195ULL;
    request.pawnIndex = 104;
    request.file = &file;
    HudSpeedHistory history;
    HudShotTracker tracker;
    HudRestoreResult result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.fileTicks == 100);
    REQUIRE(tracker.LatestBurst().hasShot);
    CHECK(tracker.LatestBurst().tick == 1060);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Recovering);
    CHECK(tracker.LatestBurst().freshTicks == 10);
    file.Close();
    std::remove((std::string(getenv("TEMP") != nullptr ? getenv("TEMP") : ".") + "/hud_test_v5_index.hudhist").c_str());

    path = WriteTestFile("hud_test_v4_index.hudhist", TestFileBytes(first, 500, players, {}, {}, 4));
    REQUIRE(file.Open(path.c_str(), &error));
    REQUIRE(HudIndexBursts(file, 0, &bursts));
    REQUIRE(bursts.size() == 2);
    CHECK(bursts[0].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[1].verdict == HudShotVerdict::Borderline);
    file.Close();
    std::remove((std::string(getenv("TEMP") != nullptr ? getenv("TEMP") : ".") + "/hud_test_v4_index.hudhist").c_str());
}

TEST_CASE("Retained calls: the game's answer goes with a live tick's shots, so a seek back replays the same verdict") {
    HudTickRecord record;
    HudTrackerCall update;
    update.kind = HudTrackerCallKind::Update;
    update.tick = 500;
    update.hasThreshold = true;
    update.threshold = 73.1f;
    update.isOnGround = 1;
    update.shots = 1;
    update.shotLimit = {true, 73.1f};
    update.recovery.itemDef = 7;
    update.hasGame = true;
    update.game = Fired(*FindHudWeapon(7), 0, 0.f);
    update.game.verdict = HudShotVerdict::Moving;
    HudRecordCall(&record, update);
    HudShotTracker tracker;
    HudSpeedHistory history;
    HudReplayRecord(record, &history, &tracker);
    CHECK(tracker.LatestBurst().verdict == HudShotVerdict::Moving);
    CHECK(tracker.LatestBurst().isFromRecord);
}

TEST_CASE("Record-only shots: a shot on the tick its shooter died, which no magazine showed") {
    HudFireBulletsStore store;
    HudFireBullets record;
    record.player = 1933792;
    record.tick = 18087;
    record.itemDef = 7;
    record.values = WithExtra(Record(0.0154979583f, 0.0006f, 10.f), 0.f, 0.f);
    record.values.mode = 0;
    store.SetWatchedFrom(18000);
    store.Add(record);
    std::vector<HudFireBullets> out;
    store.TakeRecordOnlyShots(18087 + kHudRecordOnlyDelayTicks - 1, &out);
    CHECK(out.empty());
    store.TakeRecordOnlyShots(18087 + kHudRecordOnlyDelayTicks, &out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].tick == 18087);
    store.TakeRecordOnlyShots(18200, &out);
    CHECK(out.empty());

    HudGameTicks ticks;
    HudGameTick before;
    before.tick = 18087;
    before.isOnGround = 1;
    before.isCrouched = 1;
    before.itemDef = 7;
    before.modeIndex = 0;
    before.hasPenalty = true;
    before.penalty = 0.0154979583f;
    before.hasRecoilIndex = true;
    before.recoilIndex = 10.f;
    before.hasSpeed = true;
    before.speed = 12.5f;
    HudGameTick earlier = before;
    earlier.tick = 18086;
    ticks.Note(earlier);
    ticks.Note(before);
    const HudWeapon* ak = FindHudWeapon(7);
    HudShotFacts facts;
    float speed = 0.f;
    HudRecordOnlyFacts(ticks, out.empty() ? record : out[0], ak, true, &facts, &speed);
    CHECK(facts.hasRecord);
    CHECK(facts.isOnGround == 1);
    CHECK(facts.wasOnGround == 1);
    CHECK(facts.isCrouched == 1);
    CHECK(facts.hasPenaltyBefore);
    CHECK(speed == 12.5f);
    HudShotGame game = HudJudgeShot(facts, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    HudRecordOnlyFacts(ticks, record, ak, false, &facts, &speed);
    CHECK(facts.isOnGround == -1);
    CHECK(speed == -1.f);
}

TEST_CASE("Record-only shots: a shooter who died after a stall didn't die on the shot's tick") {
    // furia-vs-natus-vincere-m3-cache: a frame read 59353, the next 59359. The shot at 59354 fell between; its
    // shooter was dead by 59359. Another died on his shot's tick, 59118, which was read.
    HudReadTicks read;
    for (int tick : {59116, 59117, 59118, 59352, 59353, 59359}) {
        read.Note(tick);
    }
    CHECK(HudIsShotOnDeathTick(read, 59118, false));
    CHECK_FALSE(HudIsShotOnDeathTick(read, 59354, false));
    CHECK_FALSE(HudIsShotOnDeathTick(read, 59118, true));
    read.Note(59118 + kHudGameTicks);
    CHECK_FALSE(read.Has(59118));
    CHECK(read.Has(59118 + kHudGameTicks));
    read.Clear();
    CHECK_FALSE(read.Has(59359));
}

TEST_CASE("Record-only shots: a Glock burst's second and third bullets; the first is the magazine's") {
    HudFireBulletsStore store;
    store.SetWatchedFrom(92900);
    for (int tick : {92967, 92970, 92973}) {
        HudFireBullets r;
        r.player = 190 + 7 * 16384;
        r.tick = tick;
        r.itemDef = 4;
        r.mode = 1;
        r.values.mode = 1;
        store.Add(r);
    }
    CHECK(HudShotTickFromTime(1452.61279f, kTick) == 92968);
    store.NoteDetected(190, 92968, 92968);
    std::vector<HudFireBullets> out;
    store.TakeRecordOnlyShots(92990, &out);
    REQUIRE(out.size() == 2);
    CHECK(out[0].tick == 92970);
    CHECK(out[1].tick == 92973);

    HudFireBulletsStore fast;
    fast.SetWatchedFrom(92900);
    for (int tick : {92967, 92970, 92973}) {
        HudFireBullets r;
        r.player = 190;
        r.tick = tick;
        r.itemDef = 4;
        fast.Add(r);
    }
    fast.NoteDetected(190, 92966, 92974);
    fast.TakeRecordOnlyShots(93000, &out);
    CHECK(out.empty());
    HudFireBulletsStore other;
    other.SetWatchedFrom(0);
    HudFireBullets r;
    r.player = 190;
    r.tick = 500;
    r.itemDef = 4;
    other.Add(r);
    other.NoteDetected(191, 490, 510);
    other.TakeRecordOnlyShots(600, &out);
    CHECK(out.size() == 1);
}

TEST_CASE("Record-only shots: not from a stretch that wasn't watched, and again when a seek plays it again") {
    HudFireBulletsStore store;
    HudFireBullets r;
    r.player = 300;
    r.tick = 1000;
    r.itemDef = 7;
    store.Add(r);
    std::vector<HudFireBullets> out;
    store.TakeRecordOnlyShots(1100, &out);
    CHECK(out.empty());
    store.SetWatchedFrom(1050);
    HudFireBullets later = r;
    later.tick = 1060;
    store.Add(later);
    HudFireBullets before = r;
    before.tick = 1040;
    store.Add(before);
    store.TakeRecordOnlyShots(1100, &out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].tick == 1060);
    store.SetWatchedFrom(1055);
    store.Add(later);
    store.TakeRecordOnlyShots(1100, &out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].tick == 1060);
    HudFireBullets old = r;
    old.tick = 0;
    store.SetWatchedFrom(-100);
    store.Add(old);
    store.TakeRecordOnlyShots(1100, &out);
    CHECK(out.empty());
}

namespace {

HudGameTicks PunchTicks(int shotTick, uint16_t item, int mode, float penalty, const float angle[3], int punchBase,
                        int recoilBase, float recoilInterp) {
    HudGameTicks ticks;
    for (int t = shotTick - 2; t <= shotTick; t++) {
        HudGameTick s;
        s.tick = t;
        s.isOnGround = 1;
        s.isCrouched = 1;
        s.itemDef = item;
        s.modeIndex = (int8_t)mode;
        s.hasPenalty = true;
        s.penalty = penalty;
        s.hasRecoilIndex = true;
        s.hasSpeed = true;
        s.hasPunch = true;
        memcpy(s.punchAngle, angle, sizeof(s.punchAngle));
        s.punchBaseTick = punchBase;
        s.recoilBaseTick = t == shotTick ? recoilBase : recoilBase - 20;
        s.recoilBaseInterp = recoilInterp;
        ticks.Note(s);
    }
    return ticks;
}

}  // namespace

TEST_CASE("Live shot facts: the history file's entry first, its punch times written from the demo") {
    const float head[3] = {-36.f, 0.f, 27.f};
    const int shotTick = 50485;
    HudGameTicks ticks = PunchTicks(shotTick, 61, 1, 0.00530795194f, head, 100964, 100967, 0.97249496f);
    HudFireBullets record;
    record.player = 189;
    record.tick = 50484;
    record.itemDef = 61;
    record.mode = 1;
    record.values = Record(0.00530795194f, 0.0015f, 0.180772483f);
    record.values.mode = 1;
    HudLiveShot shot;
    shot.ticks = &ticks;
    shot.shotTick = shotTick;
    shot.weapon = &kFrozenUsp;
    shot.record = &record;
    HudLiveJudgement live = HudJudgeLiveShot(shot, kTick);
    CHECK(live.source == HudFactsSource::Live);
    CHECK(live.game.punchDegrees == doctest::Approx(55.46).epsilon(2e-4));

    const float nan = std::nanf("");
    std::vector<TestPlayer> players = {{76561201960265731ULL, 5, "", {}}};
    for (int t = 6000; t < 6100; t++) {
        HudFileRecord r = Ak(0.f, 1, t == 6047 ? 1 : 0, 189);
        r.itemDef = 61;
        r.weaponMode = 1;
        r.isCrouched = 1;
        players[0].records.push_back(r);
    }
    TestShot entry = {0, 6047, 61, 4, {}};
    const float values[17] = {
        0.00530795194f, 0.0015f,     0.180772483f, nan, nan,  0.00530795194f, 0.0510767028f, -36.f, 0.f,
        27.f,           3.47249496f, -36.f,        0.f, 27.f, 3.47249496f,    nan,           nan};
    memcpy(entry.values, values, sizeof(values));
    std::string path = WriteTestFile("hud_test_live_file.hudhist", TestFileBytes(6000, 100, players, {entry}, {}, 5));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));
    shot.file = &file;
    shot.fileRow = 0;
    shot.fileOffset = 6047 - shotTick;
    HudLiveJudgement exact = HudJudgeLiveShot(shot, kTick);
    CHECK(exact.source == HudFactsSource::File);
    CHECK(exact.game.isJudged);
    CHECK(exact.game.verdict == HudShotVerdict::Accurate);
    CHECK(exact.game.punchDegrees == doctest::Approx(45.34).epsilon(2e-4));
    CHECK(exact.game.isPunched);
    CHECK(exact.isOnGround == 1);
    CHECK(exact.speed == 0.f);
    shot.weapon = &kFrozenGlock;
    CHECK(HudJudgeLiveShot(shot, kTick).source == HudFactsSource::Live);
    shot.weapon = &kFrozenUsp;
    shot.fileOffset = 6047 - shotTick + 1;
    CHECK(HudJudgeLiveShot(shot, kTick).source == HudFactsSource::File);
    file.Close();
    std::remove(path.c_str());
}

TEST_CASE("Live shot facts: Extra's attack time for the punch when there's no file") {
    const float body[3] = {-0.48188055f, 0.f, 0.f};
    const int shotTick = 64854;
    HudGameTicks ticks = PunchTicks(shotTick, 7, 0, 0.0149926543f, body, 129704, 129706, 0.266319036f);
    HudFireBullets record;
    record.player = 480;
    record.tick = 64853;
    record.itemDef = 7;
    record.values = WithExtra(Record(0.0149926543f, 0.0006f, 1.f), 0.f, 0.f);
    record.values.mode = 0;
    record.attackTick = 64853;
    record.attackFrac = 0.766319096f;
    HudLiveShot shot;
    shot.ticks = &ticks;
    shot.shotTick = shotTick;
    shot.weapon = FindHudWeapon(7);
    shot.record = &record;
    HudLiveJudgement extra = HudJudgeLiveShot(shot, kTick);
    CHECK(extra.source == HudFactsSource::Extra);
    CHECK(extra.game.hasPunch);
    CHECK(extra.game.punchDegrees == 0.f);
    CHECK_FALSE(extra.game.isPunched);
    record.values.hasExtra = false;
    HudLiveJudgement live = HudJudgeLiveShot(shot, kTick);
    CHECK(live.source == HudFactsSource::Live);
    CHECK(live.game.punchDegrees == doctest::Approx(0.4542).epsilon(1e-3));
    HudGameTicks demo = PunchTicks(shotTick, 7, 0, 0.0149926543f, body, 129704, 129708, 0.266319036f);
    shot.ticks = &demo;
    CHECK(HudJudgeLiveShot(shot, kTick).game.punchDegrees == 0.f);
    CHECK(std::string(HudFactsSourceName(HudFactsSource::File)) == "file");
    CHECK(std::string(HudFactsSourceName(HudFactsSource::Extra)) == "extra");
    CHECK(std::string(HudFactsSourceName(HudFactsSource::Live)) == "live");
}

TEST_CASE("Live shot facts: CS2 1.41.9.6 holds the punch base ticks in whole ticks (finding 52)") {
    const float chest[3] = {-1.841521f, 0.f, 0.f};
    const int shotTick = 135909;
    HudGameTicks ticks = PunchTicks(shotTick, 1, 0, 0.0042f, chest, 135908, 135909, 0.5f);
    CHECK(HudPunchBaseUnit(ticks.At(shotTick)) == 1);
    HudFireBullets record;
    record.player = 894;
    record.tick = 135908;
    record.itemDef = 1;
    record.values = Record(0.0042f, 0.002f, 0.f);
    HudLiveShot shot;
    shot.ticks = &ticks;
    shot.shotTick = shotTick;
    shot.weapon = FindHudWeapon(1);
    shot.record = &record;
    HudLiveJudgement faceit = HudJudgeLiveShot(shot, kTick);
    CHECK(faceit.source == HudFactsSource::Live);
    CHECK(faceit.game.punchDegrees == doctest::Approx(2.7048).epsilon(1e-4));
    CHECK(faceit.game.isPunched);
    REQUIRE(faceit.game.hasPunchTimes);
    CHECK((faceit.game.punchCleanTicks - faceit.game.punchShotTicks) * kHudPunchTickMs ==
          doctest::Approx(48.21).epsilon(1e-3));
    CHECK(faceit.game.punchGoneTicks * kHudPunchTickMs == doctest::Approx(73.31).epsilon(1e-3));

    const float hit[3] = {-2.479817f, 0.f, 0.f};
    HudGameTicks mm = PunchTicks(87915, 61, 1, 0.005699f, hit, 87915, 87915, 0.643115f);
    HudFireBullets mmRecord;
    mmRecord.player = 468;
    mmRecord.tick = 87914;
    mmRecord.itemDef = 61;
    mmRecord.mode = 1;
    mmRecord.values = WithExtra(Record(0.005699f, 0.0015f, 0.2143983f), 0.f, 0.f);
    mmRecord.values.mode = 1;
    mmRecord.attackTick = 87915;
    mmRecord.attackFrac = 0.14311485f;
    shot.ticks = &mm;
    shot.shotTick = 87915;
    shot.weapon = &kFrozenUsp;
    shot.record = &mmRecord;
    HudLiveJudgement extra = HudJudgeLiveShot(shot, kTick);
    CHECK(extra.source == HudFactsSource::Extra);
    CHECK(extra.game.punchDegrees == doctest::Approx(4.7931).epsilon(1e-4));
    CHECK(extra.game.isPunched);
    mmRecord.values.hasExtra = false;
    HudLiveJudgement live = HudJudgeLiveShot(shot, kTick);
    CHECK(live.source == HudFactsSource::Live);
    CHECK(live.game.punchDegrees == doctest::Approx(4.7931).epsilon(1e-4));

    HudGameTicks off = PunchTicks(87915, 61, 1, 0.005699f, hit, 87915, 87918, 0.643115f);
    CHECK(HudPunchBaseUnit(off.At(87915)) == 0);
    shot.ticks = &off;
    CHECK_FALSE(HudJudgeLiveShot(shot, kTick).game.hasPunch);
    mmRecord.values.hasExtra = true;
    CHECK_FALSE(HudJudgeLiveShot(shot, kTick).game.hasPunch);
    shot.ticks = &mm;
    shot.isRecordOnly = true;
    shot.isShooterDying = true;
    CHECK_FALSE(HudJudgeLiveShot(shot, kTick).game.hasPunch);
    HudGameTicks half = PunchTicks(87915, 61, 1, 0.005699f, hit, 2 * 87915, 2 * 87915 + 1, 0.143115f);
    CHECK(HudPunchBaseUnit(half.At(87915)) == kHudPunchStepsPerTick);
    HudGameTick early;
    early.hasPunch = true;
    early.tick = 6;
    early.recoilBaseTick = 8;
    CHECK(HudPunchBaseUnit(&early) == 0);
    early.tick = 7;
    early.recoilBaseTick = 14;
    CHECK(HudPunchBaseUnit(&early) == kHudPunchStepsPerTick);
    shot.ticks = &half;
    shot.isRecordOnly = false;
    shot.isShooterDying = false;
    mmRecord.values.hasExtra = false;
    CHECK(HudJudgeLiveShot(shot, kTick).game.punchDegrees == doctest::Approx(4.7931).epsilon(1e-4));
}
