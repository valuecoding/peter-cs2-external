#include "collision.hpp"
#include "debug.hpp"
#include "gfx.hpp"
#include "menu.hpp"
#include "memory.hpp"
#include "offsets.hpp"
#include "overlay.hpp"
#include "settings.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include <timeapi.h>

namespace {

constexpr float kPi = 3.14159265358979323846f;

float wrapDegrees(float angle) {
    while (angle > 180.0f) {
        angle -= 360.0f;
    }
    while (angle < -180.0f) {
        angle += 360.0f;
    }
    return angle;
}

float yawOf(const float forward[3]) {
    const float length = std::sqrt(forward[0] * forward[0] + forward[1] * forward[1]);
    if (length < 1e-6f) {
        return 0.0f;
    }
    return std::atan2(forward[1], forward[0]) * 180.0f / kPi;
   
}

float pitchOf(const float forward[3]) {
    const float horizontal = std::sqrt(forward[0] * forward[0] + forward[1] * forward[1]);
    if (horizontal < 1e-6f) {
        return 0.0f;
    }
    return std::atan2(forward[2], horizontal) * 180.0f / kPi;
}

bool worldToScreen(const float* matrix, float x, float y, float z, int screenW, int screenH,
                   float* outX, float* outY) {
    const float depth = matrix[12] * x + matrix[13] * y + matrix[14] * z + matrix[15];
    if (depth < 0.05f) {
        return false;
    }
    const float clipX = matrix[0] * x + matrix[1] * y + matrix[2] * z + matrix[3];
    const float clipY = matrix[4] * x + matrix[5] * y + matrix[6] * z + matrix[7];
    *outX = (clipX / depth + 1.0f) * 0.5f * static_cast<float>(screenW);
    *outY = (1.0f - clipY / depth) * 0.5f * static_cast<float>(screenH);
    return true;
}

void sendMouseMove(HWND game, int dx, int dy) {
    if (dx == 0 && dy == 0) {
        return;
    }
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = dx;
    input.mi.dy = dy;
    input.mi.dwFlags = MOUSEEVENTF_MOVE;
    if (!game || IsIconic(game) || !IsWindowVisible(game) || !(GetAsyncKeyState(VK_LBUTTON) & 0x8000) || GetForegroundWindow() != game) return;
    SendInput(1, &input, sizeof(INPUT));
}

HWND rootWindow(HWND window) {
    if (!window) {
        return nullptr;
    }
    return GetAncestor(window, GA_ROOT);
}

std::optional<std::uint64_t> readGlobalPointerAt(const ProcessMemory& memory,
                                                 std::uint64_t address) {
    std::uint64_t value = memory.readU64(static_cast<uintptr_t>(address));
    if (value < 0x10000) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::uint64_t> resolveController(const ProcessMemory& memory) {
    auto match = memory.findPattern(offsets::kSigLocalPlayerController);
    if (!match) {
        return std::nullopt;
    }
    auto target = memory.resolveRipRelative(*match);
    if (!target) {
        return std::nullopt;
    }
    return readGlobalPointerAt(memory, *target);
}

bool isDeathmatchRules(const ProcessMemory& memory, std::uint64_t rules) {
    for (std::uint32_t offset : {offsets::kM_pGameModeRules, offsets::kM_pGameModeRulesLegacy}) {
        const auto mode = readGlobalPointerAt(memory, rules + offset);
        if (!mode) {
            continue;
        }
        const std::uint64_t vtable = memory.readU64(static_cast<uintptr_t>(*mode));
        if (vtable < 0x10000) {
            continue;
        }
        const std::uint64_t locator = memory.readU64(static_cast<uintptr_t>(vtable - 8));
        if (locator < 0x10000) {
            continue;
        }
        std::uint32_t typeRva = 0;
        if (!memory.readBytes(static_cast<uintptr_t>(locator + 0x0C), &typeRva, sizeof(typeRva))
            || typeRva == 0) {
            continue;
        }
        char typeName[160]{};
        if (!memory.readBytes(static_cast<uintptr_t>(memory.moduleBase() + typeRva + 0x10),
                              typeName, sizeof(typeName) - 1)) {
            continue;
        }
        if (std::strstr(typeName, "CCSGameModeRules_Deathmatch") != nullptr) {
            return true;
        }
    }
    return false;
}

std::optional<std::uint64_t> resolveEntitySystem(const ProcessMemory& memory) {
    auto match = memory.findPattern(offsets::kSigGameEntitySystem);
    if (match) {
        auto target = memory.resolveRipRelative(*match);
        if (target) {
            auto value = readGlobalPointerAt(memory, *target);
            if (value) {
                return value;
            }
        }
    }
    return readGlobalPointerAt(memory, memory.moduleBase() + offsets::kRvaGameEntitySystemFallback);
}

std::optional<std::uint64_t> pointerFromCachedMatch(const ProcessMemory& memory,
                                                    std::optional<uintptr_t> match) {
    if (!match) {
        return std::nullopt;
    }
    auto target = memory.resolveRipRelative(*match);
    if (!target) {
        return std::nullopt;
    }
    return readGlobalPointerAt(memory, *target);
}

std::optional<std::uint64_t> entityFromHandle(const ProcessMemory& memory,
                                              std::uint64_t entitySystem, std::uint32_t handle) {
    if (handle == 0xFFFFFFFFu) {
        return std::nullopt;
    }
    const std::uint32_t index = handle & 0x7FFF;
    const std::uint64_t chunk = memory.readU64(
        static_cast<uintptr_t>(entitySystem + offsets::kEntityListOffset
                               + (index / offsets::kChunkSize) * 8));
    if (chunk < 0x10000) {
        return std::nullopt;
    }
    const std::uint64_t identity = chunk + (index % offsets::kChunkSize) * offsets::kIdentityStride;
    const std::int32_t storedHandle = memory.readI32(static_cast<uintptr_t>(identity + 16));
    if (static_cast<std::uint32_t>(storedHandle) != handle) {
        return std::nullopt;
    }
    return readGlobalPointerAt(memory, identity);
}

int readTeam(const ProcessMemory& memory, std::uint64_t pawn) {
    std::uint8_t team = 0;
    memory.readBytes(static_cast<uintptr_t>(pawn) + offsets::kM_iTeamNum, &team, 1);
    if (team != 2 && team != 3) {
        team = 0;
        memory.readBytes(static_cast<uintptr_t>(pawn) + offsets::kM_iTeamNumFallback, &team, 1);
        if (team != 2 && team != 3) {
            team = 0;
        }
    }
    return static_cast<int>(team);
}

std::wstring narrowToWide(const char* narrow) {
    std::wstring wide;
    for (const char* p = narrow; *p != '\0'; ++p) {
        wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*p)));
    }
    return wide;
}

std::string sanitizeName(const char* raw, std::size_t maxLength) {
    std::string clean;
    for (std::size_t i = 0; i < maxLength && raw[i] != '\0'; ++i) {
        const unsigned char ch = static_cast<unsigned char>(raw[i]);
        if (!std::isprint(ch)) {
            break;
        }
        clean.push_back(static_cast<char>(ch));
    }
    return clean;
}

bool plausibleOrigin(const float origin[3]) {
    if (!std::isfinite(origin[0]) || !std::isfinite(origin[1]) || !std::isfinite(origin[2])) {
        return false;
    }
    return std::fabs(origin[0]) < 100000.0f && std::fabs(origin[1]) < 100000.0f
           && std::fabs(origin[2]) < 100000.0f && (origin[0] != 0.0f || origin[1] != 0.0f);
}

struct GameWindow {
    HWND hwnd = nullptr;
    RECT monitor = {0, 0, 1920, 1080};
};

GameWindow findGameWindow(DWORD pid) {
    struct Search {
        DWORD pid;
        HWND best;
        long bestArea;
    } search{pid, nullptr, 0};
    EnumWindows(
        [](HWND hwnd, LPARAM param) -> BOOL {
            Search* ctx = reinterpret_cast<Search*>(param);
            DWORD windowPid = 0;
            GetWindowThreadProcessId(hwnd, &windowPid);
            if (windowPid != ctx->pid || !IsWindowVisible(hwnd)) {
                return TRUE;
            }
            RECT rect{};
            GetWindowRect(hwnd, &rect);
            const long width = rect.right - rect.left;
            const long height = rect.bottom - rect.top;
            if (width < 320 || height < 240) {
                return TRUE;
            }
            const long area = width * height;
            if (area > ctx->bestArea) {
                ctx->bestArea = area;
                ctx->best = hwnd;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    GameWindow result;
    result.hwnd = search.best;
    if (result.hwnd) {
        HMONITOR monitor = MonitorFromWindow(result.hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, &info)) {
            result.monitor = info.rcMonitor;
        }
    } else {
        result.monitor = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    }
    return result;
}

void probeOffsets(const ProcessMemory& memory, std::uint64_t controller,
                  std::uint64_t entitySystem) {
    const std::uint32_t pawnHandle =
        static_cast<std::uint32_t>(memory.readI32(static_cast<uintptr_t>(controller + 0x92C)));
    dbg::print("hPawn handle=0x%X\n", pawnHandle);
    auto pawnOpt = entityFromHandle(memory, entitySystem, pawnHandle);
    if (!pawnOpt) {
        dbg::print("pawn=-\n");
        return;
    }
    const std::uint64_t pawn = *pawnOpt;
    const std::int32_t health = memory.readI32(static_cast<uintptr_t>(pawn + 0x34C));
    std::uint8_t life = 0;
    memory.readBytes(static_cast<uintptr_t>(pawn + 0x354), &life, 1);
    std::uint8_t team = 0;
    memory.readBytes(static_cast<uintptr_t>(pawn + 0x3E7), &team, 1);
    const std::uint64_t node = memory.readU64(static_cast<uintptr_t>(pawn + 0x330));
    dbg::print("pawn=0x%llX health=%d life=%u team=%u node=0x%llX\n",
               static_cast<unsigned long long>(pawn), health, static_cast<unsigned>(life),
               static_cast<unsigned>(team), static_cast<unsigned long long>(node));
    if (node >= 0x10000) {
        float origin[3]{};
        memory.readBytes(static_cast<uintptr_t>(node + 0xC8), origin, sizeof(origin));
        dbg::print("origin=(%.1f %.1f %.1f)\n", origin[0], origin[1], origin[2]);
    }
    float viewOffset[12]{};
    memory.readBytes(static_cast<uintptr_t>(pawn + offsets::kM_vecViewOffset), viewOffset,
                     sizeof(viewOffset));
    dbg::print("viewOffset raw (0xF60..0xF8C):");
    for (float value : viewOffset) {
        dbg::print(" %.2f", value);
    }
    dbg::print("\nviewOffset floats (0xF70/0xF78/0xF80): %.2f %.2f %.2f\n",
               memory.readF32(static_cast<uintptr_t>(pawn + offsets::kM_vecViewOffsetX)),
               memory.readF32(static_cast<uintptr_t>(pawn + offsets::kM_vecViewOffsetY)),
               memory.readF32(static_cast<uintptr_t>(pawn + offsets::kM_vecViewOffsetZ)));

    dbg::print("TraceShape pattern: %s\n",
               memory.findPattern(offsets::kSigTraceShape) ? "ok" : "fehlt");

    dbg::print("Roster:\n");
    for (std::uint32_t idx = 0; idx < 65; ++idx) {
        const std::uint64_t chunk = memory.readU64(
            static_cast<uintptr_t>(entitySystem + offsets::kEntityListOffset
                                   + (idx / offsets::kChunkSize) * 8));
        if (chunk < 0x10000) {
            continue;
        }
        const std::uint64_t identity =
            chunk + (idx % offsets::kChunkSize) * offsets::kIdentityStride;
        const std::uint64_t entity = memory.readU64(static_cast<uintptr_t>(identity));
        if (entity < 0x10000) {
            continue;
        }
        char nameRaw[32]{};
        memory.readBytes(static_cast<uintptr_t>(entity + offsets::kM_iszPlayerName), nameRaw,
                         sizeof(nameRaw) - 1);
        if (nameRaw[0] == '\0' || !std::isprint(static_cast<unsigned char>(nameRaw[0]))) {
            continue;
        }
        std::uint8_t localFlag = 0;
        memory.readBytes(static_cast<uintptr_t>(entity + offsets::kM_bIsLocalPlayerController),
                         &localFlag, 1);
        const std::uint32_t handle =
            static_cast<std::uint32_t>(memory.readI32(static_cast<uintptr_t>(entity + 0x92C)));
        auto rosterPawn = entityFromHandle(memory, entitySystem, handle);
        if (!rosterPawn) {
            dbg::print("  idx %2u '%s' local=%u pawn=-\n", idx, nameRaw,
                       static_cast<unsigned>(localFlag));
            continue;
        }
        const std::int32_t rosterHealth =
            memory.readI32(static_cast<uintptr_t>(*rosterPawn + 0x34C));
        std::uint8_t rosterLife = 0;
        memory.readBytes(static_cast<uintptr_t>(*rosterPawn + 0x354), &rosterLife, 1);
        std::uint8_t rosterTeam = 0;
        memory.readBytes(static_cast<uintptr_t>(*rosterPawn + 0x3E7), &rosterTeam, 1);
        dbg::print("  idx %2u '%s' local=%u team=%u health=%d life=%u pawn=0x%llX\n", idx, nameRaw,
                   static_cast<unsigned>(localFlag), static_cast<unsigned>(rosterTeam),
                   rosterHealth, static_cast<unsigned>(rosterLife),
                   static_cast<unsigned long long>(*rosterPawn));
    }
}

struct PlayerSnap {
    int index = 0;
    std::uint64_t pawnAddr = 0;
    bool isLocal = false;
    bool dormant = false;
    int team = 0;
    int health = 0;
    std::uint8_t lifeState = 0;
    float origin[3] = {0.0f, 0.0f, 0.0f};
    float headPos[3] = {0.0f, 0.0f, 0.0f};
    bool headOk = false;
    float viewOffset[3] = {0.0f, 0.0f, 0.0f};
    bool viewOffsetOk = false;
    std::wstring name;
    std::uint32_t nameHash = 0;
};

struct AimTarget {
    int index = -1;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct AimEval {
    AimTarget target;
    float yawTarget = 0.0f;
    float pitchTarget = 0.0f;
    float delta = 0.0f;
};

}

static int runPeter(int argc, char** argv) {
    {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring logPath(exePath);
        const std::size_t slash = logPath.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            logPath.resize(slash + 1);
        }
        dbg::openLog(logPath.c_str());
    }
    bool probeMode = false;
    bool aimTestMode = false;
    std::string mapName;
    bool deathmatchMode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--probe") == 0) {
            probeMode = true;
        } else if (std::strcmp(argv[i], "--aimtest") == 0) {
            aimTestMode = true;
        } else if (std::strcmp(argv[i], "--map") == 0 && i + 1 < argc) {
            mapName = argv[++i];
        } else if (std::strcmp(argv[i], "--dm") == 0
                   || std::strcmp(argv[i], "--deathmatch") == 0) {
            deathmatchMode = true;
        }
    }

    CheatSettings settings;
    config::load(settings);
    if (aimTestMode) {
        settings.aimbotEnabled = true;
    }

    dbg::print("PETER v0.5 - CS2 external (extern, insecure)\n");
    dbg::print("INSERT = Menu | F12 = Exit | Manual clicks\n");
    dbg::print("External overlay | display mode not detected\n\n");

    ProcessMemory memory;
    while (!memory.isAttached()) {
        if (!memory.attach(L"cs2.exe", L"client.dll")) {
            Sleep(2000);
        }
    }
    dbg::print("[+] Attach an cs2.exe (PID %lu), client.dll ab Base 0x%llX, %zu MB\n", memory.pid(),
               static_cast<unsigned long long>(memory.moduleBase()),
               memory.moduleSize() / (1024 * 1024));

    SetProcessDPIAware();
    GameWindow gameWindow = findGameWindow(memory.pid());
    if (!gameWindow.hwnd) {
        dbg::print("[*] Warte auf CS2-Fenster (CS2 in den Vordergrund holen, nicht minimiert)...\n");
        for (int tries = 0; tries < 1200 && !gameWindow.hwnd; ++tries) {
            Sleep(100);
            HANDLE check = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, memory.pid());
            if (check) {
                DWORD exitCode = STILL_ACTIVE;
                GetExitCodeProcess(check, &exitCode);
                CloseHandle(check);
                if (exitCode != STILL_ACTIVE) {
                    break;
                }
            } else {
                break;
            }
            gameWindow = findGameWindow(memory.pid());
        }
    }
    if (gameWindow.hwnd) {
        dbg::print("[+] CS2-Fenster 0x%llX, Monitor %ldx%ld @ %ld,%ld\n",
                   static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(gameWindow.hwnd)),
                   gameWindow.monitor.right - gameWindow.monitor.left,
                   gameWindow.monitor.bottom - gameWindow.monitor.top, gameWindow.monitor.left,
                   gameWindow.monitor.top);
    } else {
        dbg::print("[!] CS2-Fenster nicht gefunden\n");
    }
    const RECT gameMonitor = gameWindow.monitor;
    int screenW = gameMonitor.right - gameMonitor.left;
    int screenH = gameMonitor.bottom - gameMonitor.top;

    auto entitySystem = resolveEntitySystem(memory);
    dbg::print("[+] EntitySystem: %s\n",
               entitySystem ? "ok" : "fehlt");

    if (probeMode) {
        auto controller = resolveController(memory);
        if (controller && entitySystem) {
            probeOffsets(memory, *controller, *entitySystem);
        } else {
            dbg::print("[!] Probe: Controller oder EntitySystem fehlt\n");
        }
        return 0;
    }

    std::optional<uintptr_t> controllerMatch = memory.findPattern(offsets::kSigLocalPlayerController);
    std::optional<uintptr_t> entityMatch = memory.findPattern(offsets::kSigGameEntitySystem);
    std::optional<uintptr_t> matrixMatch = memory.findPattern(offsets::kSigWorldToProjectionMatrix);
    std::optional<uintptr_t> gameRulesMatch = memory.findPattern(offsets::kSigGameRules);
    std::optional<std::uint64_t> matrixAddress =
        matrixMatch ? memory.resolveRipRelative(*matrixMatch) : std::nullopt;

    CollisionMap collision;
    bool mapReady = false;
    if (!mapName.empty()) {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        const std::filesystem::path cachePath =
            std::filesystem::path(exePath).parent_path() / "maps"
            / (std::wstring(mapName.begin(), mapName.end()) + L".col");
        dbg::print("[*] Kollision laden: %s\n", cachePath.string().c_str());
        mapReady = collision.load(cachePath, mapName);
        if (mapReady) {
            dbg::print("[+] Kollision bereit: %s, %u Dreiecke\n", mapName.c_str(),
                       collision.triangleCount());
        } else {
            dbg::print("[!] Kollision nicht geladen: %s\n", cachePath.string().c_str());
        }
    } else {
        dbg::print("[*] Keine --map angegeben: Aimbot bleibt aus\n");
    }

    Overlay overlay;
    if (!overlay.create(GetModuleHandleW(nullptr), gameMonitor.left, gameMonitor.top, screenW,
                        screenH)) {
        dbg::print("[!] Overlay-Fenster fehlgeschlagen\n");
        return 1;
    }
    dbg::print("[+] Overlay bereit: %dx%d\n", screenW, screenH);

    Menu menu;
    if (!menu.create(GetModuleHandleW(nullptr), settings)) {
        dbg::print("[!] Menue-Fenster fehlgeschlagen\n");
        return 1;
    }
    menu.setGameWindow(gameWindow.hwnd);
    menu.setAnchor(gameMonitor.left, gameMonitor.top, screenW, screenH);
    dbg::print("[+] Menue bereit: INSERT oeffnet/schliesst es\n");
    dbg::print("[+] Signaturen: controller=%s entity=%s matrix=%s\n",
               controllerMatch ? "ok" : "fehlt", entityMatch ? "ok" : "fehlt",
               matrixAddress ? "ok" : "fehlt");

    int frame = 0;
    int lastTargetsLogged = -1;
    int stickyIndex = -1;
    int lastAimIndex = -1;
    float carryX = 0.0f;
    float carryY = 0.0f;
    bool rcsActive = false;
    float rcsCarryX = 0.0f;
    float rcsCarryY = 0.0f;
    float prevPunchPitch = 0.0f;
    float prevPunchYaw = 0.0f;
    float prevApPitch = 0.0f;
    float prevApYaw = 0.0f;
    float lastAimErrYaw = 0.0f;
    float lastAimErrPitch = 0.0f;
    bool aimHadTarget = false;
    float fireHeat = 0.0f;
    int shotCounter = 0;
    auto previousTick = std::chrono::steady_clock::now();
    double loopAccumMs = 0.0;
    int loopSamples = 0;
    bool waitForRelease = true;
    bool autoDeathmatch = false;
    bool modeLogged = false;

    auto waitForFrame = [](std::chrono::steady_clock::time_point start, int milliseconds) {
        const auto end = start + std::chrono::milliseconds(milliseconds);
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(end - std::chrono::steady_clock::now());
        if (left.count() > 0) {
            MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(left.count()),
                                         QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
    };
    bool running = true;
    while (running && overlay.isCreated()) {
        const auto frameStart = std::chrono::steady_clock::now();
        menu.pumpMessages();
        if (GetAsyncKeyState(VK_F12) & 0x8000) {
            dbg::print("[panic] F12: Peter wird beendet\n");
            break;
        }

        const auto loopNow = std::chrono::steady_clock::now();
        const float rawLoopMs = std::chrono::duration<float, std::milli>(loopNow - previousTick).count();
        float dtSeconds = std::chrono::duration<float>(loopNow - previousTick).count();
        previousTick = loopNow;
        dtSeconds = std::clamp(dtSeconds, 0.004f, 0.05f);

        const HWND foreground = GetForegroundWindow();
        const HWND foregroundRoot = rootWindow(foreground);
        const bool menuVisible = menu.isVisible();
        const bool menuFocused = menuVisible && foregroundRoot == menu.handle();
        const bool gameFocused = foreground == gameWindow.hwnd && !IsIconic(gameWindow.hwnd)
                                 && IsWindowVisible(gameWindow.hwnd);
        if (menuVisible || !gameFocused) {
            waitForRelease = true;
            carryX = carryY = 0.0f;
            lastAimIndex = stickyIndex = -1;
        }
        if (gameFocused && menuVisible) {
            menu.setVisible(false, false);
            overlay.setVisible(false);
            continue;
        }
        if (!gameFocused) {
            overlay.setVisible(false);
            if (menuVisible && !menuFocused) {
                menu.setVisible(false, false);
            }
            if (menuFocused) {
                menu.tick();
            }
            if (!IsWindow(gameWindow.hwnd)) {
                    dbg::print("[*] CS2-Fenster weg, Peter faehrt runter\n");
                break;
            }
            ++frame;
            waitForFrame(frameStart, menuFocused ? 16 : 40);
            continue;
        }

        RECT bounds{};
        POINT origin{};
        if (!GetClientRect(gameWindow.hwnd, &bounds) || !ClientToScreen(gameWindow.hwnd, &origin)) {
            overlay.setVisible(false);
            waitForFrame(frameStart, 40);
            continue;
        }
        OffsetRect(&bounds, origin.x, origin.y);
        if (!overlay.setBounds(bounds)) {
            waitForFrame(frameStart, 40);
            continue;
        }
        screenW = bounds.right - bounds.left;
        screenH = bounds.bottom - bounds.top;
        menu.setAnchor(origin.x, origin.y, screenW, screenH);

        loopAccumMs += rawLoopMs;
        ++loopSamples;
        if (loopSamples >= 120) {
            dbg::print("[perf] avg loop %.2f ms ueber %d frames (ziel 16)\n",
                       loopAccumMs / loopSamples, loopSamples);
            loopAccumMs = 0.0;
            loopSamples = 0;
        }

        if (frame % 60 == 0) {
            HANDLE gameProcess =
                OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, memory.pid());
            DWORD exitCode = 0;
            bool gameAlive = false;
            if (gameProcess) {
                GetExitCodeProcess(gameProcess, &exitCode);
                gameAlive = exitCode == STILL_ACTIVE;
                CloseHandle(gameProcess);
            }
            if (!gameAlive || !IsWindow(gameWindow.hwnd)) {
                dbg::print("[*] CS2 beendet, Peter faehrt runter\n");
                break;
            }
        }

        if ((!controllerMatch || !entityMatch || !matrixAddress || !gameRulesMatch)
            && frame % 120 == 0) {
            controllerMatch = memory.findPattern(offsets::kSigLocalPlayerController);
            entityMatch = memory.findPattern(offsets::kSigGameEntitySystem);
            matrixMatch = memory.findPattern(offsets::kSigWorldToProjectionMatrix);
            matrixAddress = matrixMatch ? memory.resolveRipRelative(*matrixMatch) : std::nullopt;
            gameRulesMatch = memory.findPattern(offsets::kSigGameRules);
        }

        if (frame % 60 == 0) {
            const auto rules = pointerFromCachedMatch(memory, gameRulesMatch);
            const bool detected = rules && isDeathmatchRules(memory, *rules);
            if (detected != autoDeathmatch || !modeLogged) {
                dbg::print("[+] Spielmodus: %s\n",
                           detected ? "Deathmatch (Teamfilter aus)" : "Teamspiel (Teamfilter an)");
                modeLogged = true;
            }
            autoDeathmatch = detected;
        }
        const bool ignoreTeams = deathmatchMode || autoDeathmatch;

        auto controller = pointerFromCachedMatch(memory, controllerMatch);
        auto entitySystemValue = pointerFromCachedMatch(memory, entityMatch);
        if (!entitySystemValue) {
            entitySystemValue =
                readGlobalPointerAt(memory, memory.moduleBase() + offsets::kRvaGameEntitySystemFallback);
        }
        float matrix[16]{};
        const bool matrixOk = matrixAddress
                              && memory.readBytes(static_cast<uintptr_t>(*matrixAddress), matrix,
                                                  sizeof(matrix));

        std::vector<PlayerSnap> players;
        std::int32_t localHealth = -1;
        int localTeam = 0;
        bool localFound = false;
        bool localAlive = false;
        float eye[3] = {0.0f, 0.0f, 0.0f};
        std::uint64_t localPawn = 0;

        if (controller && entitySystemValue) {
            for (std::uint32_t idx = 0; idx < 65; ++idx) {
                const std::uint64_t chunk = memory.readU64(
                    static_cast<uintptr_t>(*entitySystemValue + offsets::kEntityListOffset
                                           + (idx / offsets::kChunkSize) * 8));
                if (chunk < 0x10000) {
                    continue;
                }
                const std::uint64_t identity =
                    chunk + (idx % offsets::kChunkSize) * offsets::kIdentityStride;
                const std::uint64_t entity = memory.readU64(static_cast<uintptr_t>(identity));
                if (entity < 0x10000) {
                    continue;
                }
                char nameRaw[32]{};
                memory.readBytes(static_cast<uintptr_t>(entity + offsets::kM_iszPlayerName), nameRaw,
                                 sizeof(nameRaw) - 1);
                if (nameRaw[0] == '\0'
                    || !std::isprint(static_cast<unsigned char>(nameRaw[0]))
                    || !std::isprint(static_cast<unsigned char>(nameRaw[1] ? nameRaw[1] : ' '))) {
                    continue;
                }
                std::uint8_t localFlag = 0;
                memory.readBytes(
                    static_cast<uintptr_t>(entity + offsets::kM_bIsLocalPlayerController),
                    &localFlag, 1);
                const std::uint32_t pawnHandle = static_cast<std::uint32_t>(
                    memory.readI32(static_cast<uintptr_t>(entity + offsets::kM_hPlayerPawn)));
                auto pawnOpt = entityFromHandle(memory, *entitySystemValue, pawnHandle);
                if (!pawnOpt) {
                    continue;
                }
                const std::uint64_t pawn = *pawnOpt;
                const std::int32_t health =
                    memory.readI32(static_cast<uintptr_t>(pawn + offsets::kM_iHealth));
                std::uint8_t lifeState = 0;
                memory.readBytes(static_cast<uintptr_t>(pawn + offsets::kM_lifeState), &lifeState,
                                 1);
                const int team = readTeam(memory, pawn);
                const std::uint64_t node =
                    memory.readU64(static_cast<uintptr_t>(pawn + offsets::kM_pGameSceneNode));
                if (node < 0x10000) {
                    continue;
                }
                std::uint8_t dormant = 0;
                memory.readBytes(static_cast<uintptr_t>(node + offsets::kM_bDormant), &dormant, 1);
                float origin[3]{};
                memory.readBytes(static_cast<uintptr_t>(node + offsets::kM_vecAbsOrigin), origin,
                                 sizeof(origin));
                if (!plausibleOrigin(origin)) {
                    continue;
                }
                PlayerSnap snap;
                snap.index = static_cast<int>(idx);
                snap.pawnAddr = pawn;
                snap.isLocal = localFlag == 1;
                snap.dormant = dormant != 0;
                snap.team = team;
                snap.health = health;
                snap.lifeState = lifeState;
                std::memcpy(snap.origin, origin, sizeof(origin));
                const std::uint64_t boneArray =
                    memory.readU64(static_cast<uintptr_t>(node + offsets::kBoneArrayPtr));
                if (boneArray > 0x10000) {
                    float head[3]{};
                    memory.readBytes(static_cast<uintptr_t>(boneArray
                                                            + offsets::kHeadBoneIndex
                                                                  * offsets::kBoneStride),
                                     head, sizeof(head));
                    const float dz = head[2] - origin[2];
                    if (std::isfinite(head[0]) && std::isfinite(head[1]) && std::isfinite(head[2])
                        && dz > 40.0f && dz < 80.0f && std::fabs(head[0] - origin[0]) < 40.0f
                        && std::fabs(head[1] - origin[1]) < 40.0f) {
                        snap.headOk = true;
                        snap.headPos[0] = head[0];
                        snap.headPos[1] = head[1];
                        snap.headPos[2] = head[2];
                    }
                }
                snap.name = narrowToWide(sanitizeName(nameRaw, sizeof(nameRaw) - 1).c_str());
                snap.nameHash = static_cast<std::uint32_t>(std::hash<std::wstring>{}(snap.name));
                const float vx = memory.readF32(
                    static_cast<uintptr_t>(pawn + offsets::kM_vecViewOffsetX));
                const float vy = memory.readF32(
                    static_cast<uintptr_t>(pawn + offsets::kM_vecViewOffsetY));
                const float vz = memory.readF32(
                    static_cast<uintptr_t>(pawn + offsets::kM_vecViewOffsetZ));
                if (std::isfinite(vx) && std::isfinite(vy) && std::isfinite(vz)
                    && std::fabs(vx) < 8.0f && std::fabs(vy) < 8.0f && vz > 30.0f && vz < 100.0f) {
                    snap.viewOffsetOk = true;
                    snap.viewOffset[0] = vx;
                    snap.viewOffset[1] = vy;
                    snap.viewOffset[2] = vz;
                }
                players.push_back(std::move(snap));
            }
        }

        for (const PlayerSnap& player : players) {
            if (player.isLocal) {
                localFound = true;
                localPawn = player.pawnAddr;
                localTeam = player.team;
                localHealth = player.health;
                localAlive = player.lifeState == 0;
                eye[0] = player.origin[0];
                eye[1] = player.origin[1];
                eye[2] = player.origin[2]
                         + (player.viewOffsetOk ? player.viewOffset[2]
                                                : offsets::kEyeHeightFallback);
                if (player.viewOffsetOk) {
                    eye[0] += player.viewOffset[0];
                    eye[1] += player.viewOffset[1];
                }
                break;
            }
        }

        const float cx = static_cast<float>(screenW) * 0.5f;
        const float cy = static_cast<float>(screenH) * 0.5f;
        float focalPx = 0.0f;
        float fovRadiusPx = 0.0f;
        if (matrixOk) {
            const float rightLen =
                std::sqrt(matrix[0] * matrix[0] + matrix[1] * matrix[1] + matrix[2] * matrix[2]);
            focalPx = 0.5f * static_cast<float>(screenW) * rightLen;
            fovRadiusPx =
                focalPx * std::tan(static_cast<float>(settings.fovDeg) * kPi / 180.0f);
        }

        std::vector<EspBox> boxes;
        int aliveEnemies = 0;
        if (matrixOk) {
            for (const PlayerSnap& player : players) {
                if (player.isLocal || player.dormant || player.lifeState != 0 || player.health <= 0) {
                    continue;
                }
                if (!ignoreTeams && localTeam != 0 && player.team == localTeam) {
                    continue;
                }
                ++aliveEnemies;
                if (!settings.espEnabled) {
                    continue;
                }
                float feetX = 0.0f;
                float feetY = 0.0f;
                float headX = 0.0f;
                float headY = 0.0f;
                if (!worldToScreen(matrix, player.origin[0], player.origin[1], player.origin[2],
                                   screenW, screenH, &feetX, &feetY)) {
                    continue;
                }
                if (!worldToScreen(matrix, player.origin[0], player.origin[1],
                                   player.origin[2] + offsets::kPlayerBoxHeight, screenW, screenH,
                                   &headX, &headY)) {
                    continue;
                }
                const float rawHeight = feetY - headY;
                if (rawHeight < 4.0f || rawHeight > static_cast<float>(screenH) * 2.2f) {
                    continue;
                }
                const float boxWidth = std::clamp(rawHeight * 0.45f, 6.0f, 420.0f);
                const float left = (feetX + headX) * 0.5f - boxWidth * 0.5f;
                const float top = headY;
                if (left > static_cast<float>(screenW) || left + boxWidth < 0.0f
                    || top > static_cast<float>(screenH) || top + rawHeight < 0.0f) {
                    continue;
                }
                EspBox box;
                box.left = left;
                box.top = top;
                box.width = boxWidth;
                box.height = rawHeight;
                box.team = player.team;
                box.health = std::clamp(player.health, 0, 100);
                box.name = player.name;
                box.nameHash = player.nameHash;
                boxes.push_back(std::move(box));
            }
        }

        OverlayFrame frameData;
        frameData.boxes = std::move(boxes);
        frameData.espEnabled = settings.espEnabled;
        frameData.showTeammates = settings.espTeammates || ignoreTeams;
        frameData.boxesOn = settings.espBoxes;
        frameData.namesOn = settings.espNames;
        frameData.healthOn = settings.espHealth;
        frameData.localTeam = localTeam;
        frameData.fovCircle = settings.fovCircle;
        frameData.fovCenterX = cx;
        frameData.fovCenterY = cy;
        frameData.fovRadius = fovRadiusPx;
        overlay.render(frameData, gameWindow.hwnd);

        menu.setStatus(settings.calibrated, aliveEnemies);

        const int visibleCount = static_cast<int>(frameData.boxes.size());
        if (visibleCount != lastTargetsLogged && frame % 120 == 0) {
            dbg::print("[esp] boxes=%d aliveEnemies=%d localTeam=%d localHp=%d\n", visibleCount,
                       aliveEnemies, localTeam, localHealth);
            lastTargetsLogged = visibleCount;
        }

        const bool lmbDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        bool aimMovedThisFrame = false;
        aimHadTarget = false;
        if (!lmbDown && !menuVisible) waitForRelease = false;
        const bool aimAllowed = settings.aimbotEnabled && settings.calibrated && matrixOk
                                && localFound && localAlive && gameFocused
                                && mapReady && collision.isReady()
                                && lmbDown && !waitForRelease && !menuVisible;
        if (aimAllowed) {
            int aimCandidates = 0;
            int aimInFov = 0;
            int aimVisible = 0;
            const float forward[3] = {matrix[12], matrix[13], matrix[14]};
            const float yawNow = yawOf(forward);
            const float pitchNow = pitchOf(forward);

            std::vector<AimEval> evals;
            evals.reserve(players.size());
            for (const PlayerSnap& player : players) {
                if (player.isLocal || player.dormant || player.lifeState != 0 || player.health <= 0) {
                    continue;
                }
                if (!ignoreTeams && localTeam != 0 && player.team == localTeam) {
                    continue;
                }
                ++aimCandidates;
                const bool useHeadBone = settings.aimHead && player.headOk;
                const float aimX = useHeadBone ? player.headPos[0] : player.origin[0];
                const float aimY = useHeadBone ? player.headPos[1] : player.origin[1];
                const float aimZ = useHeadBone
                                       ? player.headPos[2]
                                       : player.origin[2] + (settings.aimHead
                                                                 ? settings.aimHeightHead
                                                                 : settings.aimHeightChest);
                float screenX = 0.0f;
                float screenY = 0.0f;
                if (!worldToScreen(matrix, aimX, aimY, aimZ, screenW, screenH, &screenX,
                                   &screenY)) {
                    continue;
                }
                const float offX = screenX - cx;
                const float offY = screenY - cy;
                if (fovRadiusPx > 0.0f && offX * offX + offY * offY > fovRadiusPx * fovRadiusPx) {
                    continue;
                }
                ++aimInFov;
                const std::array<float, 3> viewPoint = {eye[0], eye[1], eye[2]};
                const std::array<float, 3> aimPoint = {aimX, aimY, aimZ};
                const bool clear = collision.visible(viewPoint, aimPoint);
                if (frame % 60 == 0) {
                    dbg::print(
                        "[aimcand] idx=%d head=%d aim=(%.1f,%.1f,%.1f) originZ=%.1f screen=(%.0f,%.0f) "
                        "clear=%d\n",
                        player.index, useHeadBone ? 1 : 0, aimX, aimY, aimZ, player.origin[2],
                        screenX, screenY, clear ? 1 : 0);
                }
                if (!clear) {
                    continue;
                }
                ++aimVisible;
                const float dx = aimX - eye[0];
                const float dy = aimY - eye[1];
                const float dz = aimZ - eye[2];
                AimEval eval;
                eval.target.index = player.index;
                eval.target.x = player.origin[0];
                eval.target.y = player.origin[1];
                eval.target.z = player.origin[2];
                eval.yawTarget = std::atan2(dy, dx) * 180.0f / kPi;
                eval.pitchTarget =
                    std::atan2(dz, std::sqrt(dx * dx + dy * dy)) * 180.0f / kPi;
                eval.delta = std::fabs(wrapDegrees(eval.yawTarget - yawNow))
                             + std::fabs(eval.pitchTarget - pitchNow);
                evals.push_back(eval);
            }

            const AimEval* chosen = nullptr;
            float bestDelta = 1e9f;
            const AimEval* sticky = nullptr;
            for (const AimEval& eval : evals) {
                if (eval.delta < bestDelta) {
                    bestDelta = eval.delta;
                    chosen = &eval;
                }
                if (eval.target.index == stickyIndex) {
                    sticky = &eval;
                }
            }
            if (sticky && chosen && sticky->delta <= chosen->delta * 1.6f) {
                chosen = sticky;
            }
            if (chosen) {
                stickyIndex = chosen->target.index;
            } else {
                stickyIndex = -1;
            }
            if (frame % 60 == 0) {
                dbg::print(
                    "[aimdbg] eye=(%.1f,%.1f,%.1f) cand=%d fov=%d visible=%d eval=%zu chosen=%d\n",
                    eye[0], eye[1], eye[2], aimCandidates, aimInFov, aimVisible, evals.size(),
                    chosen ? chosen->target.index : -1);
            }

            if (chosen) {
                if (chosen->target.index != lastAimIndex) {
                    carryX = 0.0f;
                    carryY = 0.0f;
                }
                lastAimIndex = chosen->target.index;
                const float dyaw = wrapDegrees(chosen->yawTarget - yawNow);
                const float dpitch = chosen->pitchTarget - pitchNow;
                lastAimErrYaw = dyaw;
                lastAimErrPitch = dpitch;
                aimHadTarget = true;
                const float speed =
                    std::clamp((100.0f - static_cast<float>(settings.smoothing)) / 100.0f, 0.03f,
                               1.0f);
                float step = 1.0f - std::pow(1.0f - speed, dtSeconds / 0.0166667f);
                step = std::clamp(step, 0.0f, 1.0f);
                carryX += dyaw * settings.countsPerDegree * settings.yawSign * step;
                carryY += dpitch * settings.countsPerDegree * settings.pitchSign * step;
                int moveX = static_cast<int>(carryX);
                int moveY = static_cast<int>(carryY);
                carryX -= static_cast<float>(moveX);
                carryY -= static_cast<float>(moveY);
                const int moveLimit = 800;
                moveX = std::clamp(moveX, -moveLimit, moveLimit);
                moveY = std::clamp(moveY, -moveLimit, moveLimit);
                if (std::fabs(carryX) > 6.0f) {
                    carryX = 0.0f;
                }
                if (std::fabs(carryY) > 6.0f) {
                    carryY = 0.0f;
                }
                if (frame % 60 == 0) {
                    dbg::print(
                        "[aim] yawNow=%.2f pitchNow=%.2f yawT=%.2f pitchT=%.2f mv=(%d,%d) "
                        "smooth=%d cpd=%.1f tgt=%d\n",
                        yawNow, pitchNow, chosen->yawTarget, chosen->pitchTarget, moveX, moveY,
                        settings.smoothing, settings.countsPerDegree, chosen->target.index);
                }
                sendMouseMove(gameWindow.hwnd, moveX, moveY);
                aimMovedThisFrame = true;
            } else {
                carryX = 0.0f;
                carryY = 0.0f;
                lastAimIndex = -1;
            }
        } else {
            carryX = 0.0f;
            carryY = 0.0f;
            lastAimIndex = -1;
            stickyIndex = -1;
        }

        const bool rcsEligible = settings.rcsEnabled && settings.calibrated && localFound
                                 && localAlive && gameFocused && !menuVisible && localPawn != 0;
        if (rcsEligible && lmbDown) {
            const std::uint64_t cam =
                memory.readU64(static_cast<uintptr_t>(localPawn + offsets::kM_pCameraServices));
            if (cam > 0x10000) {
                const float punchPitch =
                    memory.readF32(static_cast<uintptr_t>(cam + offsets::kCameraViewPunchAngle));
                float apPitch = 0.0f;
                float apYaw = 0.0f;
                const std::uint64_t aps = memory.readU64(
                    static_cast<uintptr_t>(localPawn + offsets::kM_pAimPunchServices));
                if (aps > 0x10000) {
                    apPitch = memory.readF32(
                        static_cast<uintptr_t>(aps + offsets::kAimPunchPredictable));
                    apYaw = memory.readF32(
                        static_cast<uintptr_t>(aps + offsets::kAimPunchPredictable + 4));
                }
                if (std::isfinite(punchPitch) && std::isfinite(apPitch) && std::isfinite(apYaw)) {
                    if (!rcsActive) {
                        rcsActive = true;
                        prevPunchPitch = punchPitch;
                        prevApPitch = apPitch;
                        prevApYaw = apYaw;
                        rcsCarryX = 0.0f;
                        rcsCarryY = 0.0f;
                    }
                    const float dKick = punchPitch - prevPunchPitch;
                    prevPunchPitch = punchPitch;
                    const float dApPitch = apPitch - prevApPitch;
                    const float dApYaw = apYaw - prevApYaw;
                    prevApPitch = apPitch;
                    prevApYaw = apYaw;

                    fireHeat *= 0.90f;
                    const bool freshKick = dKick < -0.12f;
                    if (freshKick) {
                        fireHeat += 1.0f;
                        ++shotCounter;
                        dbg::print("[shot] n=%d view=%.2f ap=(%.2f,%.2f) dAp=(%.2f,%.2f) "
                                   "errPitch=%.2f tgt=%d aimMoved=%d\n",
                                   shotCounter, punchPitch, apPitch, apYaw, dApPitch, dApYaw,
                                   aimHadTarget ? lastAimErrPitch : 0.0f,
                                   aimHadTarget ? lastAimIndex : -1, aimMovedThisFrame ? 1 : 0);
                    }
                    const bool spraying = fireHeat >= 1.5f;
                    if (spraying && !aimMovedThisFrame) {
                        if (dApPitch < 0.0f && dApPitch > -3.0f) {
                            rcsCarryY += dApPitch * settings.rcsStrength
                                         * settings.countsPerDegree * settings.pitchSign;
                        }
                        if (std::fabs(dApYaw) < 1.5f) {
                            rcsCarryX += -dApYaw * settings.rcsStrength
                                         * settings.countsPerDegree * settings.yawSign;
                        }
                        int rcsX = static_cast<int>(rcsCarryX);
                        int rcsY = static_cast<int>(rcsCarryY);
                        rcsCarryX -= static_cast<float>(rcsX);
                        rcsCarryY -= static_cast<float>(rcsY);
                        rcsX = std::clamp(rcsX, -400, 400);
                        rcsY = std::clamp(rcsY, -400, 400);
                        if (rcsX != 0 || rcsY != 0) {
                            sendMouseMove(gameWindow.hwnd, rcsX, rcsY);
                        }
                        if (rcsY != 0 || rcsX != 0) {
                            dbg::print("[rcs] ap=(%.2f,%.2f) dAp=(%.2f,%.2f) mv=(%d,%d)\n", apPitch,
                                       apYaw, dApPitch, dApYaw, rcsX, rcsY);
                        }
                    } else {
                        rcsCarryX = 0.0f;
                        rcsCarryY = 0.0f;
                    }
                }
            }
        } else {
            rcsActive = false;
            rcsCarryX = 0.0f;
            rcsCarryY = 0.0f;
            fireHeat = 0.0f;
        }

        menu.tick();
        ++frame;
        waitForFrame(frameStart, 16);
    }

    menu.destroy();
    overlay.destroy();
    memory.detach();
    dbg::print("[*] Peter beendet\n");
    return 0;
}

int main(int argc, char** argv) {
    const HANDLE singleInstance = CreateMutexW(nullptr, true, L"Local\\PeterSingleInstance");
    if (singleInstance && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr,
                    L"Peter laeuft schon einmal. Das alte Peter-Fenster beenden "
                    L"oder in der Taskleiste schliessen, dann neu starten.",
                    L"PETER", MB_OK | MB_ICONWARNING);
        return 1;
    }
    if (!gfx::startup()) {
        MessageBoxW(nullptr, L"GDI+ konnte nicht gestartet werden.", L"PETER",
                    MB_OK | MB_ICONERROR);
        return 1;
    }
    const bool hiRes = timeBeginPeriod(1) == TIMERR_NOERROR;
    const int code = runPeter(argc, argv);
    if (hiRes) {
        timeEndPeriod(1);
    }
    gfx::shutdown();
    if (code != 0) {
        const std::wstring message =
            L"PETER wurde mit Fehler beendet (Code " + std::to_wstring(code) +
            L").\nDetails stehen in peter.log neben der EXE.";
        MessageBoxW(nullptr, message.c_str(), L"PETER", MB_OK | MB_ICONERROR);
    }
    return code;
}
