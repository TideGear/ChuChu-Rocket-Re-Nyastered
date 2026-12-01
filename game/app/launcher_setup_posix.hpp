// RecompLauncher "prepare" step on Linux and macOS: runs tools/prepare.py (next to the program) with the player's game folder.
// Windows uses launcher_setup.hpp (PowerShell). Needs Python 3.10+ with Pillow on the PATH; prepare.py explains what is missing.
#pragma once
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <unistd.h>
static int prepareLauncherAssets(int argc, char** argv) {
    if (argc < 3) { puts("Usage: ccr --prepare <game folder> [--cache <data folder>] [--download-python]"); return 1; }
    std::string cache;
    bool haveCache = false;
    bool downloadPython = false;
    for (int i = 3; i < argc; ++i) {
        if (!strcmp(argv[i], "--download-python")) downloadPython = true;
        else if (!strcmp(argv[i], "--cache") && i + 1 < argc && argv[i + 1][0] != '\0') { cache = argv[++i]; haveCache = true; }
        else { puts("Usage: ccr --prepare <game folder> [--cache <data folder>] [--download-python]"); return 1; }
    }
    if (!haveCache) unsetenv("CCR_SETUP_CACHE");
    char* bp = SDL_GetBasePath(); std::string base = bp ? bp : "./"; if (bp) SDL_free(bp);
    std::string script = base + "tools/prepare.py";
    if (access(script.c_str(), R_OK) != 0) script = base + "../tools/prepare.py";
    if (access(script.c_str(), R_OK) != 0) script = base + "../../tools/prepare.py";
    if (access(script.c_str(), R_OK) != 0) { printf("Setup script not found beside the game or in the source checkout: %s\n", script.c_str()); return 1; }
    std::vector<std::string> args{script, "--game-files", argv[2]};
    if (!cache.empty()) { args.push_back("--cache"); args.push_back(cache); }
    if (downloadPython) args.push_back("--download-python");
    std::vector<char*> execArgs{const_cast<char*>("python3")};
    for (auto& arg : args) execArgs.push_back(arg.data());
    execArgs.push_back(nullptr);
    execvp("python3", execArgs.data());
    execArgs[0] = const_cast<char*>("python");
    execvp("python", execArgs.data());
    puts("Python 3 was not found. Install python3 and Pillow (for example: sudo apt install python3 python3-pil, or sudo pacman -S python python-pillow), then run setup again.");
    return 1;
}
