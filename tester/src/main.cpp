#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <vector>
#include <string>

// Function to print the last N lines of a file
void print_last_lines(const char* filepath, int max_lines) {
    FILE* f = fopen(filepath, "r");
    if (!f) {
        printf("\x1b[31mCould not open log file: %s\x1b[0m\n", filepath);
        return;
    }

    std::vector<std::string> lines;
    char buffer[256];
    while (fgets(buffer, sizeof(buffer), f)) {
        // Strip trailing newline
        size_t len = strlen(buffer);
        if (len > 0 && buffer[len - 1] == '\n') {
            buffer[len - 1] = '\0';
        }
        lines.push_back(buffer);
    }
    fclose(f);

    int total_lines = lines.size();
    int start = total_lines - max_lines;
    if (start < 0) start = 0;

    printf("\x1b[36mShowing lines %d to %d of %d:\x1b[0m\n", start + 1, total_lines, total_lines);
    for (int i = start; i < total_lines; i++) {
        printf("  %s\n", lines[i].c_str());
    }
}

// Function to list files in a directory and check redirection
void check_redirection(const char* dirpath) {
    DIR* dir = opendir(dirpath);
    if (!dir) {
        printf("\x1b[31m[FAIL] Directory '%s' does not exist or is not readable.\x1b[0m\n", dirpath);
        return;
    }

    struct dirent* entry;
    std::vector<std::string> items;
    while ((entry = readdir(dir)) != nullptr) {
        std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        items.push_back(name);
    }
    closedir(dir);

    if (items.empty()) {
        printf("\x1b[33m[EMPTY] Directory '%s' is empty.\x1b[0m\n", dirpath);
        printf("No redirected games found. Check if the external HD contains game files.\n");
    } else {
        printf("\x1b[32m[SUCCESS] Redirection active! Found %zu files in '%s':\x1b[0m\n", items.size(), dirpath);
        int max_show = items.size() > 8 ? 8 : items.size();
        for (int i = 0; i < max_show; i++) {
            printf("  - %s\n", items[i].c_str());
        }
        if (items.size() > 8) {
            printf("  - ... and %zu more items\n", items.size() - 8);
        }
    }
}

int main(int argc, char **argv) {
    consoleInit(NULL);

    PadState pad;
    padInitializeDefault(&pad);

    printf("\x1b[36;1m=============================================\x1b[0m\n");
    printf("\x1b[36;1m      sys-usbredir Homebrew Tester v1.0      \x1b[0m\n");
    printf("\x1b[36;1m=============================================\x1b[0m\n");
    printf("Controls:\n");
    printf("  \x1b[33m[A]\x1b[0m   Refresh diagnostic tests\n");
    printf("  \x1b[33m[+]\x1b[0m   Exit back to Homebrew Menu\n\n");

    bool refresh = true;

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 kDown = padGetButtonsDown(&pad);

        if (kDown & HidNpadButton_Plus) {
            break; // Exit to hbmenu
        }

        if (kDown & HidNpadButton_A) {
            refresh = true;
        }

        if (refresh) {
            // Clear screen (ANSI escape code) and reprint header
            printf("\x1b[2J\x1b[H");
            printf("\x1b[36;1m=============================================\x1b[0m\n");
            printf("\x1b[36;1m      sys-usbredir Homebrew Tester v1.0      \x1b[0m\n");
            printf("\x1b[36;1m=============================================\x1b[0m\n");
            printf("Controls: \x1b[33m[A]\x1b[0m Refresh | \x1b[33m[+]\x1b[0m Exit\n\n");

            // --- TEST 1: Check fallback log file ---
            printf("\x1b[35;1m--- Test 1: SD Root Log (sdmc:/log_usbredir.txt) ---\x1b[0m\n");
            struct stat st;
            if (stat("sdmc:/log_usbredir.txt", &st) == 0) {
                printf("\x1b[32m[OK] Log file found on SD root (%lld bytes).\x1b[0m\n", st.st_size);
                print_last_lines("sdmc:/log_usbredir.txt", 8);
            } else {
                printf("\x1b[31m[NOT FOUND] sdmc:/log_usbredir.txt does not exist.\x1b[0m\n");
            }
            printf("\n");

            // --- TEST 2: Check subfolder log file ---
            printf("\x1b[35;1m--- Test 2: Standard Log (sdmc:/config/usbredir/logs/log.txt) ---\x1b[0m\n");
            if (stat("sdmc:/config/usbredir/logs/log.txt", &st) == 0) {
                printf("\x1b[32m[OK] Standard log file found (%lld bytes).\x1b[0m\n", st.st_size);
                print_last_lines("sdmc:/config/usbredir/logs/log.txt", 8);
            } else {
                printf("\x1b[31m[NOT FOUND] sdmc:/config/usbredir/logs/log.txt does not exist.\x1b[0m\n");
            }
            printf("\n");

            // --- TEST 3: Check redirection ---
            printf("\x1b[35;1m--- Test 3: Redirection Check (sdmc:/tico/roms) ---\x1b[0m\n");
            check_redirection("sdmc:/tico/roms");
            printf("\n");

            printf("\x1b[37;2mDiagnostic complete. Waiting for input...\x1b[0m\n");
            refresh = false;
        }

        consoleUpdate(NULL);
    }

    consoleExit(NULL);
    return 0;
}
