#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "hud_game_shot.h"

constexpr uint32_t kHudHistoryFileVersion = 9;
constexpr uint32_t kHudHistoryFileOldestVersion = 1;
constexpr uint32_t kHudHistoryShotsFromGameEvents = 1u << 0;
constexpr uint32_t kHudHistoryShotTable = 1u << 1;

struct HudFileRecord {
    bool isPresent = false;
    bool isAlive = false;
    bool hasVelocity = false;
    bool hasButtons = false;
    float vx = 0.f;
    float vy = 0.f;
    uint64_t buttons = 0;
    uint16_t itemDef = 0;
    uint16_t pawnIndex = 0;
    int isOnGround = -1;
    int isScoped = -1;
    int weaponMode = -1;
    int shots = 0;
    bool hasModifier = false;
    bool isHit = false;
    bool isInMatch = true;
    int isCrouched = -1;
    float modifier = -1.f;
};

constexpr int kHudHistoryRecordSize = 28;
constexpr int HudHistoryRecordSize(uint32_t version) { return version >= 8 ? kHudHistoryRecordSize : 24; }

struct HudFileShot {
    int player = 0;
    int tick = 0;
    uint16_t itemDef = 0;
    bool isShooterDying = false;
    HudFireRecord record;
    bool hasPenaltyBefore = false;
    float penaltyBefore = 0.f;
    bool hasPenaltyAfter = false;
    float penaltyAfter = 0.f;
    bool hasRecoilIndexBefore = false;
    float recoilIndexBefore = 0.f;
    bool hasPunchBefore = false;
    HudHitPunchState punchBefore;
    bool hasPunchAfter = false;
    HudHitPunchState punchAfter;
    int hitsEnemy = -1;
};

constexpr int kHudHistoryShotEntrySize = 80;

constexpr uint16_t kHudKillHeadshot = 1u << 0;
constexpr uint16_t kHudKillWallbang = 1u << 1;
constexpr uint16_t kHudKillThroughSmoke = 1u << 2;
constexpr uint16_t kHudKillNoScope = 1u << 3;
constexpr uint16_t kHudKillAttackerBlind = 1u << 4;
constexpr uint16_t kHudKillTeamKill = 1u << 5;
constexpr uint16_t kHudKillInMatch = 1u << 6;
constexpr uint16_t kHudKillFlashAssist = 1u << 7;
constexpr uint16_t kHudKillAfterPlant = 1u << 8;

// A player_death event.
struct HudFileKill {
    int tick = 0;
    int killer = -1;
    int victim = 0;
    int assister = -1;
    uint16_t itemDef = 0;
    uint16_t flags = 0;
    int round = 0;
    float roundSeconds = -1.f;
    float roundTimeSeconds = -1.f;
    float distance = -1.f;
    std::string weapon;
};

constexpr int kHudHistoryKillEntrySize = 64;

// A tick m_unpredictableBaseTick changed to nonzero, on the same pawn as the tick before: a tick or two before
// HudFileRecord::isHit. Arm, leg and helmeted head hits set none.
struct HudFileKick {
    int player = 0;
    int tick = 0;
    float angle[3] = {};
};

constexpr int kHudHistoryKickEntrySize = 24;

const HudFileKick* HudFindKick(const std::vector<HudFileKick>& kicks, int player, int fromTick, int toTick);

HudFileRecord HudDecodeHistoryRecord(const uint8_t* bytes, uint32_t version = kHudHistoryFileVersion);

struct HudFilePlayer {
    uint64_t steamId = 0;
    int controllerIndex = 0;
    std::string name;
};

class HudHistoryFile {
   public:
    HudHistoryFile() = default;
    ~HudHistoryFile();
    HudHistoryFile(const HudHistoryFile&) = delete;
    HudHistoryFile& operator=(const HudHistoryFile&) = delete;

    static constexpr const char* kNotOpened = "can't be opened";
    bool Open(const char* path, std::string* error);
#if defined(_WIN32) || defined(HUD_MINIMAL)
    bool Open(const wchar_t* path, std::string* error);
#endif
    void Close();
    bool IsOpen() const { return file_ != nullptr; }

    int FirstTick() const { return firstTick_; }
    int LastTick() const { return firstTick_ + tickCount_ - 1; }
    float TickInterval() const { return tickInterval_; }
    int PlayerCount() const { return (int)players_.size(); }
    uint32_t Version() const { return version_; }
    uint32_t Flags() const { return flags_; }
    const std::string& MapName() const { return mapName_; }
    uint64_t PlayerSteamId(int player) const { return players_[player].steamId; }
    int PlayerControllerIndex(int player) const { return players_[player].controllerIndex; }
    const std::string& PlayerName(int player) const { return players_[player].name; }
    const std::vector<HudFilePlayer>& Players() const { return players_; }

    int FindPlayer(uint64_t steamId, int controllerIndex) const;

    bool Read(int player, int from, int to, std::vector<HudFileRecord>* out) const;

    bool HasShotTable() const { return hasShotTable_; }
    const std::vector<HudFileShot>& Shots() const { return shots_; }
    const HudFileShot* ShotAt(int player, int tick, int* count = nullptr) const;

    bool HasKillTable() const { return hasKillTable_; }
    const std::vector<HudFileKill>& Kills() const { return kills_; }

    bool HasKickTable() const { return hasKickTable_; }
    const std::vector<HudFileKick>& Kicks() const { return kicks_; }

   private:
    bool Read(std::FILE* file, std::string* error);

    std::FILE* file_ = nullptr;
    uint32_t version_ = 0;
    int recordSize_ = kHudHistoryRecordSize;
    uint32_t headerSize_ = 0;
    uint32_t playerEntrySize_ = 0;
    int firstTick_ = 0;
    int tickCount_ = 0;
    float tickInterval_ = 0.f;
    uint32_t flags_ = 0;
    std::string mapName_;
    std::vector<HudFilePlayer> players_;
    bool hasShotTable_ = false;
    std::vector<HudFileShot> shots_;
    bool hasKillTable_ = false;
    std::vector<HudFileKill> kills_;
    bool hasKickTable_ = false;
    std::vector<HudFileKick> kicks_;
};
