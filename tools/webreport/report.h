#pragma once

#include <string>

#include "hud_history_file.h"

constexpr int kReportGraphTicksBefore = 64;
constexpr int kReportGraphTicksAfter = 40;

// The demo and its players.
std::string ReportDemoJson(const HudHistoryFile& file);
// One player's counts, lines and first shots; "null" when the player can't be read.
std::string ReportPlayerJson(const HudHistoryFile& file, int player);
// Both, for every player: what the equality check compares.
std::string ReportJson(const HudHistoryFile& file);
