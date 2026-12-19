#include "hud_history_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#ifdef _WIN32
#include <share.h>
#else
#include "win_files.h"
#endif

static const char kMagic[8] = {'H', 'U', 'D', 'H', 'I', 'S', 'T', '\0'};
constexpr uint32_t kHeaderSize = 96;
constexpr uint32_t kPlayerEntrySize = 64;
constexpr int kNameOffset = 16;
constexpr int kNameSize = 48;
constexpr int kMapNameOffset = 56;
constexpr int kMapNameSize = 32;
constexpr int kShotCountOffset = 88;
constexpr int kShotEntrySizeOffset = 92;
constexpr uint32_t kKillHeaderSize = 104;
constexpr int kKillCountOffset = 96;
constexpr int kKillEntrySizeOffset = 100;
constexpr int kKillWeaponOffset = 36;
constexpr int kKillWeaponSize = 28;
constexpr uint32_t kNoPlayer = 0xFFFFFFFFu;
constexpr uint32_t kMaxKills = 1u << 16;
constexpr uint32_t kKickHeaderSize = 112;
constexpr int kKickCountOffset = 104;
constexpr int kKickEntrySizeOffset = 108;
constexpr uint32_t kMaxKicks = 1u << 20;
constexpr uint16_t kShotHasExtra = 1u << 0;
constexpr uint16_t kShotShooterDied = 1u << 1;
constexpr uint16_t kShotModeSecondary = 1u << 2;
constexpr uint16_t kShotHitsEnemy = 1u << 3;
constexpr uint32_t kMaxShots = 1u << 20;
constexpr uint32_t kMaxPlayers = 256;

static uint16_t U16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t U32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t U64(const uint8_t* p) { return (uint64_t)U32(p) | (uint64_t)U32(p + 4) << 32; }

static float F32(const uint8_t* p) {
    uint32_t bits = U32(p);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static int TriState(int bits) { return bits == 2 ? 1 : bits == 1 ? 0 : -1; }

static std::string FixedString(const uint8_t* p, int size) {
    int length = 0;
    while (length < size && p[length] != 0) {
        length++;
    }
    return std::string((const char*)p, length);
}

static bool Seek(std::FILE* file, int64_t offset) {
#ifdef _WIN32
    return _fseeki64(file, offset, SEEK_SET) == 0;
#else
    return fseeko(file, (off_t)offset, SEEK_SET) == 0;
#endif
}

HudFileRecord HudDecodeHistoryRecord(const uint8_t* bytes, uint32_t version) {
    HudFileRecord record;
    uint8_t flags = bytes[20];
    uint8_t state = bytes[21];
    record.isPresent = (flags & 1) != 0;
    record.isAlive = (flags & 2) != 0;
    record.hasVelocity = (flags & 4) != 0;
    record.hasButtons = (flags & 8) != 0;
    record.hasModifier = (flags & 16) != 0;
    record.isHit = (flags & 32) != 0;
    record.isInMatch = version < 3 || (flags & 64) != 0;
    record.vx = F32(bytes);
    record.vy = F32(bytes + 4);
    record.buttons = U64(bytes + 8);
    record.itemDef = U16(bytes + 16);
    record.pawnIndex = U16(bytes + 18);
    record.isOnGround = TriState(state & 3);
    record.isScoped = TriState(state >> 2 & 3);
    record.weaponMode = TriState(state >> 4 & 3);
    record.isCrouched = version >= 4 ? TriState(state >> 6 & 3) : -1;
    record.shots = bytes[22];
    if (version >= 8 && (flags & 128) != 0) {
        float modifier = F32(bytes + 24);
        record.modifier = std::isfinite(modifier) && modifier >= 0.f ? modifier : -1.f;
    }
    return record;
}

static bool Known(float value) { return !std::isnan(value); }

static HudFileShot DecodeShot(const uint8_t* bytes, uint32_t version) {
    HudFileShot shot;
    shot.player = (int)U32(bytes);
    shot.tick = (int)U32(bytes + 4);
    shot.itemDef = U16(bytes + 8);
    uint16_t flags = U16(bytes + 10);
    shot.hitsEnemy = version >= 7 ? ((flags & kShotHitsEnemy) != 0 ? 1 : 0) : -1;
    bool hasExtra = (flags & kShotHasExtra) != 0;
    shot.isShooterDying = (flags & kShotShooterDied) != 0;
    shot.record.mode = (flags & kShotModeSecondary) != 0 ? 1 : 0;
    shot.record.inaccuracy = F32(bytes + 12);
    shot.record.spread = F32(bytes + 16);
    float recoilIndex = F32(bytes + 20);
    shot.hasRecoilIndexBefore = Known(recoilIndex);
    shot.recoilIndexBefore = shot.hasRecoilIndexBefore ? recoilIndex : 0.f;
    shot.record.recoilIndex = shot.recoilIndexBefore;
    float move = F32(bytes + 24);
    float air = F32(bytes + 28);
    shot.record.hasExtra = hasExtra && Known(move) && Known(air);
    shot.record.inaccuracyMove = shot.record.hasExtra ? move : 0.f;
    shot.record.inaccuracyAir = shot.record.hasExtra ? air : 0.f;
    float before = F32(bytes + 32);
    float after = F32(bytes + 36);
    shot.hasPenaltyBefore = Known(before);
    shot.penaltyBefore = shot.hasPenaltyBefore ? before : 0.f;
    shot.hasPenaltyAfter = Known(after);
    shot.penaltyAfter = shot.hasPenaltyAfter ? after : 0.f;
    auto punch = [&](int at, HudHitPunchState* state) {
        for (int i = 0; i < 3; i++) {
            state->angle[i] = F32(bytes + at + 4 * i);
        }
        state->ticksSinceBase = F32(bytes + at + 12);
        return Known(state->angle[0]) && Known(state->angle[1]) && Known(state->angle[2]) &&
               Known(state->ticksSinceBase);
    };
    shot.hasPunchBefore = punch(40, &shot.punchBefore);
    shot.hasPunchAfter = punch(56, &shot.punchAfter);
    return shot;
}

static HudFileKill DecodeKill(const uint8_t* bytes) {
    HudFileKill kill;
    auto player = [](uint32_t value) { return value == kNoPlayer ? -1 : (int)value; };
    auto known = [](float value) { return Known(value) ? value : -1.f; };
    kill.tick = (int)U32(bytes);
    kill.killer = player(U32(bytes + 4));
    kill.victim = (int)U32(bytes + 8);
    kill.assister = player(U32(bytes + 12));
    kill.itemDef = U16(bytes + 16);
    kill.flags = U16(bytes + 18);
    kill.round = U16(bytes + 20);
    kill.roundSeconds = known(F32(bytes + 24));
    kill.roundTimeSeconds = known(F32(bytes + 28));
    kill.distance = known(F32(bytes + 32));
    kill.weapon = FixedString(bytes + kKillWeaponOffset, kKillWeaponSize);
    return kill;
}

HudHistoryFile::~HudHistoryFile() { Close(); }

void HudHistoryFile::Close() {
    if (file_ != nullptr) {
        std::fclose(file_);
        file_ = nullptr;
    }
    players_.clear();
    tickCount_ = 0;
    recordSize_ = kHudHistoryRecordSize;
    hasShotTable_ = false;
    shots_.clear();
    hasKillTable_ = false;
    kills_.clear();
    hasKickTable_ = false;
    kicks_.clear();
}

bool HudHistoryFile::Open(const char* path, std::string* error) {
#ifdef _WIN32
    return Read(_fsopen(path, "rb", _SH_DENYNO), error);
#else
    return Read(std::fopen(path, "rb"), error);
#endif
}

#ifdef _WIN32
bool HudHistoryFile::Open(const wchar_t* path, std::string* error) {
    return Read(_wfsopen(path, L"rb", _SH_DENYNO), error);
}
#elif defined(HUD_MINIMAL)
bool HudHistoryFile::Open(const wchar_t* path, std::string* error) { return Open(Narrow(path).c_str(), error); }
#endif

bool HudHistoryFile::Read(std::FILE* file, std::string* error) {
    Close();
    file_ = file;
    auto fail = [&](const char* reason) {
        if (error != nullptr) {
            *error = reason;
        }
        Close();
        return false;
    };

    if (file_ == nullptr) {
        return fail(kNotOpened);
    }

    uint8_t header[kHeaderSize];
    if (std::fread(header, 1, sizeof(header), file_) != sizeof(header)) {
        return fail("too short for its header");
    }
    if (memcmp(header, kMagic, sizeof(kMagic)) != 0) {
        return fail("not a history file");
    }
    uint32_t version = U32(header + 8);
    if (version < kHudHistoryFileOldestVersion || version > kHudHistoryFileVersion) {
        return fail("another version of the history file");
    }
    version_ = version;
    headerSize_ = U32(header + 12);
    playerEntrySize_ = U32(header + 16);
    uint32_t recordSize = U32(header + 20);
    uint32_t playerCount = U32(header + 24);
    firstTick_ = (int)U32(header + 28);
    tickCount_ = (int)U32(header + 32);
    tickInterval_ = F32(header + 36);
    flags_ = U32(header + 48);
    mapName_ = FixedString(header + kMapNameOffset, kMapNameSize);
    recordSize_ = HudHistoryRecordSize(version);
    if (headerSize_ < kHeaderSize || playerEntrySize_ < kPlayerEntrySize || recordSize != (uint32_t)recordSize_ ||
        playerCount == 0 || playerCount > kMaxPlayers || tickCount_ <= 0 ||
        !(tickInterval_ > 0.f && tickInterval_ < 1.f)) {
        return fail("header out of range");
    }

    std::vector<uint8_t> entry(playerEntrySize_);
    if (!Seek(file_, headerSize_)) {
        return fail("can't be read");
    }
    for (uint32_t i = 0; i < playerCount; i++) {
        if (std::fread(entry.data(), 1, entry.size(), file_) != entry.size()) {
            return fail("cut short in its player table");
        }
        HudFilePlayer player;
        player.steamId = U64(entry.data());
        player.controllerIndex = (int)U32(entry.data() + 8);
        player.name = FixedString(entry.data() + kNameOffset, kNameSize);
        players_.push_back(player);
    }

    int64_t end = (int64_t)headerSize_ + (int64_t)playerCount * playerEntrySize_ +
                  (int64_t)playerCount * tickCount_ * recordSize_;
    uint8_t last[kHudHistoryRecordSize];
    if (!Seek(file_, end - recordSize_) || std::fread(last, 1, (size_t)recordSize_, file_) != (size_t)recordSize_) {
        return fail("cut short in its records");
    }

    uint32_t killCount = 0;
    uint32_t killEntrySize = 0;
    if (version_ >= 6) {
        uint8_t more[kKillHeaderSize - kHeaderSize];
        if (headerSize_ < kKillHeaderSize || !Seek(file_, kHeaderSize) ||
            std::fread(more, 1, sizeof(more), file_) != sizeof(more)) {
            return fail("header out of range");
        }
        killCount = U32(more + (kKillCountOffset - kHeaderSize));
        killEntrySize = U32(more + (kKillEntrySizeOffset - kHeaderSize));
        if (killEntrySize < (uint32_t)kHudHistoryKillEntrySize || killEntrySize > 4096 || killCount > kMaxKills) {
            return fail("kill table out of range");
        }
    }

    int64_t shotTableSize = 0;
    if (version_ >= 5 && (flags_ & kHudHistoryShotTable) != 0) {
        uint32_t shotCount = U32(header + kShotCountOffset);
        uint32_t entrySize = U32(header + kShotEntrySizeOffset);
        if (entrySize < (uint32_t)kHudHistoryShotEntrySize || entrySize > 4096 || shotCount > kMaxShots) {
            return fail("shot table out of range");
        }
        std::vector<uint8_t> table((size_t)shotCount * entrySize);
        if (shotCount > 0 && (!Seek(file_, end) || std::fread(table.data(), 1, table.size(), file_) != table.size())) {
            return fail("cut short in its shot table");
        }
        shots_.reserve(shotCount);
        for (uint32_t i = 0; i < shotCount; i++) {
            HudFileShot shot = DecodeShot(table.data() + (size_t)i * entrySize, version_);
            if (shot.player < 0 || shot.player >= (int)playerCount || shot.tick < firstTick_ ||
                shot.tick > LastTick()) {
                return fail("shot table out of range");
            }
            shots_.push_back(shot);
        }
        std::stable_sort(shots_.begin(), shots_.end(), [](const HudFileShot& a, const HudFileShot& b) {
            return a.tick != b.tick ? a.tick < b.tick : a.player < b.player;
        });
        hasShotTable_ = true;
        shotTableSize = (int64_t)shotCount * entrySize;
    }

    if (version_ >= 6) {
        std::vector<uint8_t> table((size_t)killCount * killEntrySize);
        if (killCount > 0 &&
            (!Seek(file_, end + shotTableSize) || std::fread(table.data(), 1, table.size(), file_) != table.size())) {
            return fail("cut short in its kill table");
        }
        kills_.reserve(killCount);
        for (uint32_t i = 0; i < killCount; i++) {
            HudFileKill kill = DecodeKill(table.data() + (size_t)i * killEntrySize);
            if (kill.victim < 0 || kill.victim >= (int)playerCount || kill.killer >= (int)playerCount ||
                kill.assister >= (int)playerCount || kill.tick < firstTick_ || kill.tick > LastTick()) {
                return fail("kill table out of range");
            }
            kills_.push_back(kill);
        }
        std::stable_sort(kills_.begin(), kills_.end(),
                         [](const HudFileKill& a, const HudFileKill& b) { return a.tick < b.tick; });
        hasKillTable_ = true;
    }

    if (version_ >= 9) {
        uint8_t more[kKickHeaderSize - kKillHeaderSize];
        if (headerSize_ < kKickHeaderSize || !Seek(file_, kKillHeaderSize) ||
            std::fread(more, 1, sizeof(more), file_) != sizeof(more)) {
            return fail("header out of range");
        }
        uint32_t kickCount = U32(more + (kKickCountOffset - kKillHeaderSize));
        uint32_t kickEntrySize = U32(more + (kKickEntrySizeOffset - kKillHeaderSize));
        if (kickEntrySize < (uint32_t)kHudHistoryKickEntrySize || kickEntrySize > 4096 || kickCount > kMaxKicks) {
            return fail("kick table out of range");
        }
        int64_t killTableSize = (int64_t)killCount * killEntrySize;
        std::vector<uint8_t> table((size_t)kickCount * kickEntrySize);
        if (kickCount > 0 && (!Seek(file_, end + shotTableSize + killTableSize) ||
                              std::fread(table.data(), 1, table.size(), file_) != table.size())) {
            return fail("cut short in its kick table");
        }
        kicks_.reserve(kickCount);
        for (uint32_t i = 0; i < kickCount; i++) {
            const uint8_t* bytes = table.data() + (size_t)i * kickEntrySize;
            uint32_t player = U32(bytes);
            HudFileKick kick;
            kick.player = player < playerCount ? (int)player : -1;
            kick.tick = (int)U32(bytes + 4);
            for (int axis = 0; axis < 3; axis++) {
                kick.angle[axis] = F32(bytes + 8 + 4 * axis);
            }
            if (kick.player < 0 || kick.tick < firstTick_ || kick.tick > LastTick()) {
                return fail("kick table out of range");
            }
            kicks_.push_back(kick);
        }
        std::stable_sort(kicks_.begin(), kicks_.end(), [](const HudFileKick& a, const HudFileKick& b) {
            return a.tick != b.tick ? a.tick < b.tick : a.player < b.player;
        });
        hasKickTable_ = true;
    }
    return true;
}

const HudFileKick* HudFindKick(const std::vector<HudFileKick>& kicks, int player, int fromTick, int toTick) {
    auto it = std::upper_bound(kicks.begin(), kicks.end(), toTick,
                               [](int tick, const HudFileKick& kick) { return tick < kick.tick; });
    while (it != kicks.begin()) {
        --it;
        if (it->tick < fromTick) {
            break;
        }
        if (it->player == player) {
            return &*it;
        }
    }
    return nullptr;
}

const HudFileShot* HudHistoryFile::ShotAt(int player, int tick, int* count) const {
    if (count != nullptr) {
        *count = 0;
    }
    auto it = std::lower_bound(shots_.begin(), shots_.end(), std::make_pair(tick, player),
                               [](const HudFileShot& shot, const std::pair<int, int>& key) {
                                   return shot.tick != key.first ? shot.tick < key.first : shot.player < key.second;
                               });
    if (it == shots_.end() || it->tick != tick || it->player != player) {
        return nullptr;
    }
    if (count != nullptr) {
        for (auto next = it; next != shots_.end() && next->tick == tick && next->player == player; ++next) {
            (*count)++;
        }
    }
    return &*it;
}

int HudHistoryFile::FindPlayer(uint64_t steamId, int controllerIndex) const {
    for (size_t i = 0; i < players_.size(); i++) {
        const HudFilePlayer& player = players_[i];
        if (steamId != 0 ? player.steamId == steamId
                         : player.steamId == 0 && player.controllerIndex == controllerIndex) {
            return (int)i;
        }
    }
    return -1;
}

bool HudHistoryFile::Read(int player, int from, int to, std::vector<HudFileRecord>* out) const {
    out->clear();
    if (file_ == nullptr || player < 0 || player >= (int)players_.size() || to < from) {
        return false;
    }
    out->resize((size_t)(to - from + 1));
    int first = from > firstTick_ ? from : firstTick_;
    int last = to < LastTick() ? to : LastTick();
    if (first > last) {
        return true;
    }

    int64_t records = (int64_t)headerSize_ + (int64_t)players_.size() * playerEntrySize_;
    int64_t offset = records + ((int64_t)player * tickCount_ + (first - firstTick_)) * recordSize_;
    size_t count = (size_t)(last - first + 1);
    std::vector<uint8_t> bytes(count * (size_t)recordSize_);
    if (!Seek(file_, offset) || std::fread(bytes.data(), 1, bytes.size(), file_) != bytes.size()) {
        out->clear();
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        (*out)[(size_t)(first - from) + i] = HudDecodeHistoryRecord(bytes.data() + i * recordSize_, version_);
    }
    return true;
}
