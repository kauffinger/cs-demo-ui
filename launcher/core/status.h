#pragma once

#include <string>
#include <vector>

#include "events.h"

class HudLogWatch {
   public:
    std::vector<EventLine> Feed(const std::string& text);

   private:
    std::vector<EventLine> SentencesFor(const std::string& line);
    void FollowLine(const std::string& line, std::vector<EventLine>* said);
    bool IsFollowedPlayer(const std::string& line) const;

    std::string partial_;
    bool hasSaidRunning_ = false;
    bool hasSaidInactive_ = false;
    bool hasSaidPlayers_ = false;
    bool hasSaidFields_ = false;
    bool hasSaidKills_ = false;
    bool hasSaidFollowPresent_ = false;
    bool hasSaidFollowMissing_ = false;
    std::string followPlayer_;
};

// The newest CS2 this version was tried with, on Windows.
inline constexpr const char* kCheckedCs2Version = "1.42.0.2";

std::string Cs2PatchVersion(const std::string& steamInf);
int CompareVersions(const std::string& a, const std::string& b);
std::string Cs2VersionLine(const std::string& version, const std::string& checked);

// policy: the code integrity policy's name, as Windows logs it.
std::string PluginBlockedLine(const std::string& file, const std::string& policy, const std::string& game);
