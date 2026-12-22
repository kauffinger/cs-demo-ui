#include "player.h"

#include <cstdlib>

#include "vdf.h"

static uint64_t NumberIn(const VdfNode& user, const char* key) {
    const VdfNode* node = FindVdfChild(user, key);
    return node != nullptr && !node->isBlock ? strtoull(node->value.c_str(), nullptr, 10) : 0;
}

uint32_t SignedInAccount(uint32_t activeUser, const std::string& loginUsers) {
    if (activeUser != 0) {
        return activeUser;
    }
    VdfNode root;
    std::string ignored;
    const VdfNode* users = ParseVdf(loginUsers, &root, &ignored) ? FindVdfChild(root, "users") : nullptr;
    uint32_t account = 0;
    uint64_t latest = 0;
    for (const VdfNode& user : users != nullptr ? users->children : std::vector<VdfNode>()) {
        uint64_t steamId = strtoull(user.key.c_str(), nullptr, 10);
        if (steamId <= kSteamId64Base || steamId - kSteamId64Base > UINT32_MAX) {
            continue;
        }
        if (NumberIn(user, "MostRecent") == 1) {
            return (uint32_t)(steamId - kSteamId64Base);
        }
        uint64_t signedInAt = NumberIn(user, "timestamp");
        if (account == 0 || signedInAt > latest) {
            account = (uint32_t)(steamId - kSteamId64Base);
            latest = signedInAt;
        }
    }
    return account;
}

FollowChoice ChooseFollowPlayer(const FollowSetting& setting, const char* source, uint32_t activeAccount) {
    FollowChoice choice;
    if (setting.mode == FollowMode::Auto) {
        if (activeAccount != 0) {
            choice.steamId = kSteamId64Base + activeAccount;
            choice.how = "you (the Steam account signed in, " + std::to_string(choice.steamId) + ")";
            choice.isYou = true;
        }
        return choice;
    }
    if (setting.mode == FollowMode::Off) {
        return choice;
    }
    std::string id = std::to_string(setting.steamId);
    choice.steamId = setting.steamId;
    choice.isYou = activeAccount != 0 && setting.steamId == kSteamId64Base + activeAccount;
    choice.how = choice.isYou ? "you (" + id + ", " + source + ")" : "player " + id + " (" + source + ")";
    return choice;
}
