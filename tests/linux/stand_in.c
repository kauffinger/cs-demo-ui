// Stands in for CS2 and for Steam in test_launcher.py, which needs real programs: the launcher looks for them by
// name in /proc and compares their executable with the one in the game folder.
//   STAND_IN_RECORD  file that gets the arguments, then the environment, one per line
//   STAND_IN_QUIT    runs until this file exists; without it, until killed
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern char** environ;

int main(int argc, char** argv) {
    const char* name = strrchr(argv[0], '/');
    name = name != NULL ? name + 1 : argv[0];
    const char* record = strcmp(name, "steam") != 0 ? getenv("STAND_IN_RECORD") : NULL;
    if (record != NULL) {
        char partial[4096];
        snprintf(partial, sizeof(partial), "%s.partial", record);
        FILE* file = fopen(partial, "w");
        if (file == NULL) {
            return 1;
        }
        for (int i = 0; i < argc; i++) {
            fprintf(file, "arg %s\n", argv[i]);
        }
        for (char** variable = environ; *variable != NULL; variable++) {
            fprintf(file, "env %s\n", *variable);
        }
        fclose(file);
        rename(partial, record);
    }
    const char* quit = strcmp(name, "steam") != 0 ? getenv("STAND_IN_QUIT") : NULL;
    while (quit == NULL || access(quit, F_OK) != 0) {
        usleep(50000);
    }
    return 0;
}
