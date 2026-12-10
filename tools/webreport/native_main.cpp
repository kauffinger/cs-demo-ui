// The same JSON from a native build, and the index rows of tests/index_dump.cpp, for check.mjs.
//   report-native file.hudhist            the report's JSON
//   report-native --index file.hudhist    hud_tests --index's rows
#include <cstdio>
#include <cstring>
#include <string>

#include "index_dump.h"
#include "report.h"

int main(int argc, char** argv) {
    if (argc == 3 && strcmp(argv[1], "--index") == 0) {
        return RunIndexDump(argc, argv);
    }
    if (argc != 2) {
        fprintf(stderr, "usage: report-native [--index] file.hudhist\n");
        return 2;
    }
    HudHistoryFile file;
    std::string error;
    if (!file.Open(argv[1], &error)) {
        fprintf(stderr, "%s: %s\n", argv[1], error.c_str());
        return 1;
    }
    fputs(ReportJson(file).c_str(), stdout);
    return 0;
}
