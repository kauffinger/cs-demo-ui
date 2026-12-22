#include "summary.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <sstream>

#include "hud_ticks.h"

namespace {

int Median(std::vector<int> values) {
    if (values.empty()) {
        return -1;
    }
    std::sort(values.begin(), values.end());
    size_t half = values.size() / 2;
    return values.size() % 2 != 0 ? values[half] : (int)std::lround((values[half - 1] + values[half]) / 2.0);
}

int Percent(int part, int whole) { return whole > 0 ? (int)std::lround(100.0 * part / whole) : 0; }

std::vector<std::string> SplitCsvLine(const std::string& line) {
    std::vector<std::string> fields;
    std::stringstream stream(line);
    std::string field;
    while (std::getline(stream, field, ',')) {
        fields.push_back(field);
    }
    return fields;
}

enum : size_t { kDateColumn, kDemoColumn, kMapColumn, kSteamIdColumn, kFirstCountColumn };
const struct {
    const char* name;
    int DemoSummary::* count;
} kCounts[] = {
    {"first_shots", &DemoSummary::firstShots},
    {"accurate", &DemoSummary::accurate},
    {"tagged", &DemoSummary::tagged},
    {"too_early", &DemoSummary::tooEarly},
    {"median_too_early_ms", &DemoSummary::medianTooEarlyMs},
    {"kept_moving", &DemoSummary::keptMoving},
    {"moving_other", &DemoSummary::movingOther},
    {"in_air", &DemoSummary::inAir},
    {"at_limit", &DemoSummary::atLimit},
    {"unknown", &DemoSummary::unknown},
    {"holding", &DemoSummary::holding},
    {"gliding", &DemoSummary::gliding},
    {"counter_strafing", &DemoSummary::counterStrafing},
    {"recovering", &DemoSummary::recovering},
};

size_t CountColumn(int DemoSummary::* count) {
    size_t i = 0;
    while (i + 1 < std::size(kCounts) && kCounts[i].count != count) {
        i++;
    }
    return kFirstCountColumn + i;
}

bool IsHeader(const std::vector<std::string>& fields) { return !fields.empty() && fields[kDateColumn] == "date"; }

std::string CsvField(std::string text) {
    std::replace(text.begin(), text.end(), ',', ' ');
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::replace(text.begin(), text.end(), '\r', ' ');
    return text;
}

}  // namespace

// C4062: an enumerator a switch leaves out.
#pragma warning(push)
#pragma warning(error : 4062)
DemoSummary SummarizeBursts(const std::vector<HudIndexedBurst>& bursts, float tickInterval) {
    DemoSummary s;
    float interval = HudTickIntervalOrDefault(tickInterval);
    auto milliseconds = [&](int ticks) { return (int)std::lround(ticks * interval * 1000.f); };
    std::vector<int> tooEarly;
    std::vector<int> counterTooEarly;
    for (const HudIndexedBurst& burst : bursts) {
        if (!burst.isInMatch) {
            continue;
        }
        s.firstShots++;
        switch (burst.verdict) {
            case HudShotVerdict::Accurate:
                s.accurate++;
                s.tagged += burst.isStopFromHit ? 1 : 0;
                break;
            case HudShotVerdict::Moving:
                if (burst.ticksUntilAccurate > 0) {
                    s.tooEarly++;
                    tooEarly.push_back(milliseconds(burst.ticksUntilAccurate));
                } else if (burst.ticksUntilAccurate == kHudKeptMoving) {
                    s.keptMoving++;
                } else {
                    s.movingOther++;
                }
                switch (burst.keys) {
                    case HudMoveKeys::Holding:
                        s.holding++;
                        break;
                    case HudMoveKeys::Gliding:
                        s.gliding++;
                        break;
                    case HudMoveKeys::CounterStrafing:
                        s.counterStrafing++;
                        if (burst.ticksUntilAccurate > 0) {
                            counterTooEarly.push_back(milliseconds(burst.ticksUntilAccurate));
                        }
                        break;
                    case HudMoveKeys::Other:
                    case HudMoveKeys::Unknown:
                        break;
                }
                break;
            case HudShotVerdict::InAir:
                s.inAir++;
                break;
            case HudShotVerdict::Recovering:
                s.recovering++;
                break;
            case HudShotVerdict::Borderline:
                s.atLimit++;
                break;
            case HudShotVerdict::Unknown:
                s.unknown++;
                break;
        }
    }
    s.medianTooEarlyMs = Median(tooEarly);
    s.medianCounterStrafingMs = Median(counterTooEarly);
    return s;
}
#pragma warning(pop)

std::string SummaryOwner(const std::string& name) {
    if (name.empty()) {
        return "your";
    }
    std::string clean = name;
    for (char& c : clean) {
        if ((unsigned char)c < 0x20 || c == 0x7f) {
            c = ' ';
        }
    }
    return clean + "'s";
}

std::string PractiseLine(const DemoSummary& s, const std::string& name) {
    int moving = s.tooEarly + s.keptMoving + s.movingOther;
    int best = std::max({s.holding, s.gliding, s.counterStrafing});
    if (best < kPractiseMinShots) {
        return "";
    }
    bool isYou = name.empty();
    std::string owner = SummaryOwner(name);
    char line[480];
    if (s.holding == best) {
        snprintf(line, sizeof(line),
                 "One thing to practise: %d of %s %d moving first shots went with a movement key still held. Let "
                 "go and counter-strafe before %s.",
                 s.holding, owner.c_str(), moving, isYou ? "you shoot" : "shooting");
    } else if (s.gliding == best) {
        snprintf(line, sizeof(line),
                 "One thing to practise: %d of %s %d moving first shots went while %s to a stop after "
                 "letting go of the key. Tap the opposite key to stop sooner.",
                 s.gliding, owner.c_str(), moving, isYou ? "you glided" : "gliding");
    } else {
        std::string howEarly = s.medianCounterStrafingMs > 0
                                   ? ", a median " + std::to_string(s.medianCounterStrafingMs) + " ms too early"
                                   : "";
        snprintf(line, sizeof(line),
                 "One thing to practise: %d of %s %d moving first shots went mid counter-strafe%s. Wait a moment "
                 "longer before %s.",
                 s.counterStrafing, owner.c_str(), moving, howEarly.c_str(), isYou ? "you fire" : "firing");
    }
    return line;
}

std::vector<std::string> FormatSummary(const DemoSummary& s, const std::string& name) {
    std::vector<std::string> lines;
    if (s.JudgedShots() <= 0) {
        return lines;
    }
    std::string owner = name.empty() ? "Your" : SummaryOwner(name);
    lines.push_back(owner + " first shots in this demo (each burst's first, warmup left out):");
    std::string counts = "  " + std::to_string(s.JudgedShots()) + " first shots: " + std::to_string(s.accurate) +
                         " accurate (" + std::to_string(Percent(s.accurate, s.JudgedShots())) + "%)";
    if (s.tagged > 0) {
        counts += ", " + std::to_string(s.tagged) + " of them tagged";
    }
    lines.push_back(counts + ", " + SummaryBreakdown(s));
    return lines;
}

std::string SummaryBreakdown(const DemoSummary& s) {
    std::string text = std::to_string(s.tooEarly) + " too early";
    if (s.medianTooEarlyMs > 0) {
        text += " (median " + std::to_string(s.medianTooEarlyMs) + " ms)";
    }
    text += ", " + std::to_string(s.keptMoving) + " kept moving, " + std::to_string(s.inAir) + " in the air";
    if (s.recovering > 0) {
        text += ", " + std::to_string(s.recovering) + " still recovering from a landing, draw or scope";
    }
    if (s.atLimit > 0) {
        text += ", " + std::to_string(s.atLimit) + " at the limit (excluded)";
    }
    if (s.movingOther > 0) {
        text += ", " + std::to_string(s.movingOther) + " moving with timing unavailable";
    }
    if (s.unknown > 0) {
        text += ", " + std::to_string(s.unknown) + " unknown (excluded)";
    }
    return text;
}

std::string ScoreText(const DemoSummary& s, const PooledProgress& pooled, const std::string& name) {
    char numbers[96];
    snprintf(numbers, sizeof(numbers), "%d %d %d %d %d %d ", s.accurate, s.JudgedShots(), s.tagged, pooled.accurate,
             pooled.firstShots, pooled.demos);
    return numbers + SummaryOwner(name);
}

std::string ProgressCsvHeader() {
    std::string header = "date,demo,map,steamid";
    for (const auto& column : kCounts) {
        header += std::string(",") + column.name;
    }
    return header + "\n";
}

std::string ProgressCsvRow(const std::string& date, const std::string& demo, const std::string& map, uint64_t steamId,
                           const DemoSummary& s) {
    std::ostringstream row;
    row << CsvField(date) << ',' << CsvField(demo) << ',' << CsvField(map) << ',' << steamId;
    for (const auto& column : kCounts) {
        row << ',' << s.*column.count;
    }
    row << '\n';
    return row.str();
}

std::string ProgressCsvWith(const std::string& csvText, const std::string& row, uint64_t steamId,
                            const std::string& demo) {
    std::string id = std::to_string(steamId);
    std::string stored = CsvField(demo);
    std::string out = ProgressCsvHeader();
    std::stringstream stream(csvText);
    std::string line;
    while (std::getline(stream, line)) {
        std::string bare = !line.empty() && line.back() == '\r' ? line.substr(0, line.size() - 1) : line;
        std::vector<std::string> fields = SplitCsvLine(bare);
        if (IsHeader(fields)) {
            continue;
        }
        if (fields.size() > kSteamIdColumn && fields[kDemoColumn] == stored && fields[kSteamIdColumn] == id) {
            continue;
        }
        if (!bare.empty()) {
            out += line + "\n";
        }
    }
    return out + row;
}

PooledProgress PoolProgress(const std::string& csvText, uint64_t steamId, const std::string& demo, int last) {
    const size_t firstShots = CountColumn(&DemoSummary::firstShots);
    const size_t accurate = CountColumn(&DemoSummary::accurate);
    const size_t atLimit = CountColumn(&DemoSummary::atLimit);
    const size_t unknown = CountColumn(&DemoSummary::unknown);
    std::vector<std::vector<std::string>> rows;
    std::stringstream stream(csvText);
    std::string line;
    std::string id = std::to_string(steamId);
    std::string stored = CsvField(demo);
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        std::vector<std::string> fields = SplitCsvLine(line);
        if (fields.size() > std::max(firstShots, accurate) && !IsHeader(fields) && fields[kSteamIdColumn] == id &&
            fields[kDemoColumn] != stored) {
            rows.push_back(fields);
        }
    }
    PooledProgress pooled;
    std::vector<std::string> seen;
    for (size_t i = rows.size(); i-- > 0 && pooled.demos < last;) {
        if (std::find(seen.begin(), seen.end(), rows[i][kDemoColumn]) != seen.end()) {
            continue;
        }
        seen.push_back(rows[i][kDemoColumn]);
        auto count = [&](size_t column) { return column < rows[i].size() ? atoi(rows[i][column].c_str()) : 0; };
        DemoSummary s;
        s.firstShots = count(firstShots);
        s.atLimit = count(atLimit);
        s.unknown = count(unknown);
        if (s.JudgedShots() <= 0) {
            continue;
        }
        pooled.demos++;
        pooled.firstShots += s.JudgedShots();
        pooled.accurate += count(accurate);
    }
    return pooled;
}

std::string PooledLine(const PooledProgress& pooled, const std::string& name) {
    if (pooled.demos <= 0 || pooled.firstShots <= 0) {
        return "";
    }
    std::string owner = name.empty() ? "Your" : SummaryOwner(name);
    std::string which =
        pooled.demos == 1 ? " other demo: " : " last " + std::to_string(pooled.demos) + " other demos together: ";
    return owner + which + std::to_string(Percent(pooled.accurate, pooled.firstShots)) + "% accurate of " +
           std::to_string(pooled.firstShots) + " first shots.";
}
