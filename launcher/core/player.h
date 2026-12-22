#pragma once

#include <cstdint>
#include <string>

#include "config.h"

struct FollowChoice {
    uint64_t steamId = 0;
    std::string how;
    bool isYou = false;
};

// Steam's ActiveUser, or, where that reads 0 while signed in (finding 79), the account in loginusers.vdf that signed in
// last. 0 when neither names one.
uint32_t SignedInAccount(uint32_t activeUser, const std::string& loginUsers);

FollowChoice ChooseFollowPlayer(const FollowSetting& setting, const char* source, uint32_t activeAccount);
