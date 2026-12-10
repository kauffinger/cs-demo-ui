// rules.wasm: the page's worker writes the history file where fopen finds it, then asks for JSON.
#include <string>

#include "report.h"

static HudHistoryFile file;
static std::string text;

extern "C" {

__attribute__((export_name("report_open"))) int ReportOpen() {
    std::string error;
    if (!file.Open("/history", &error)) {
        text = error;
        return 0;
    }
    return 1;
}

// The last text: an error after report_open returned 0, else the JSON asked for.
__attribute__((export_name("report_text"))) const char* ReportText() { return text.c_str(); }
__attribute__((export_name("report_text_size"))) int ReportTextSize() { return (int)text.size(); }

__attribute__((export_name("report_demo"))) void ReportDemo() { text = ReportDemoJson(file); }
__attribute__((export_name("report_player"))) void ReportPlayer(int player) { text = ReportPlayerJson(file, player); }
__attribute__((export_name("report_all"))) void ReportAll() { text = ReportJson(file); }
}
