#pragma once

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>

struct CheatSettings {
    bool aimbotEnabled = false;
    bool calibrated = false;
    bool aimHead = true;
    bool fovCircle = true;
    bool espEnabled = true;
    bool espBoxes = true;
    bool espNames = true;
    bool espHealth = true;
    bool espTeammates = true;
    int fovDeg = 15;
    int smoothing = 40;
    float countsPerDegree = 45.0f;
    float yawSign = 1.0f;
    float pitchSign = 1.0f;
    float aimHeightHead = 64.0f;
    float aimHeightChest = 42.0f;
    bool rcsEnabled = true;
    float rcsStrength = 0.6f;
};

namespace config {

inline std::wstring filePath() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring dir(path);
    const std::size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        dir.resize(slash + 1);
    }
    return dir + L"peter.ini";
}

inline void load(CheatSettings& settings) {
    const std::wstring path = filePath();
    auto readInt = [&path](const wchar_t* section, const wchar_t* key, int fallback) -> int {
        return static_cast<int>(GetPrivateProfileIntW(section, key, fallback, path.c_str()));
    };
    auto readFloat = [&path](const wchar_t* section, const wchar_t* key, float fallback) -> float {
        wchar_t buffer[32]{};
        GetPrivateProfileStringW(section, key, nullptr, buffer, 32, path.c_str());
        if (buffer[0] == L'\0') {
            return fallback;
        }
        return static_cast<float>(std::wcstod(buffer, nullptr));
    };
    const CheatSettings defaults;

    settings.aimbotEnabled =
        readInt(L"Aimbot", L"enabled", defaults.aimbotEnabled ? 1 : 0) != 0;
    settings.calibrated = readInt(L"Aimbot", L"calibrated", defaults.calibrated ? 1 : 0) != 0;
    settings.aimHead = readInt(L"Aimbot", L"head", defaults.aimHead ? 1 : 0) != 0;
    settings.fovCircle = readInt(L"Aimbot", L"fovCircle", defaults.fovCircle ? 1 : 0) != 0;
    settings.fovDeg = readInt(L"Aimbot", L"fovDeg", defaults.fovDeg);
    settings.smoothing = readInt(L"Aimbot", L"smoothing", defaults.smoothing);
    settings.countsPerDegree =
        readFloat(L"Aimbot", L"countsPerDegree", defaults.countsPerDegree);
    settings.yawSign = readFloat(L"Aimbot", L"yawSign", defaults.yawSign);
    settings.pitchSign = readFloat(L"Aimbot", L"pitchSign", defaults.pitchSign);
    settings.aimHeightHead = readFloat(L"Aimbot", L"aimHeightHead", defaults.aimHeightHead);
    settings.aimHeightChest = readFloat(L"Aimbot", L"aimHeightChest", defaults.aimHeightChest);
    settings.rcsEnabled = readInt(L"Aimbot", L"rcs", defaults.rcsEnabled ? 1 : 0) != 0;
    settings.rcsStrength = readFloat(L"Aimbot", L"rcsStrength", defaults.rcsStrength);

    settings.espEnabled = readInt(L"Esp", L"enabled", defaults.espEnabled ? 1 : 0) != 0;
    settings.espBoxes = readInt(L"Esp", L"boxes", defaults.espBoxes ? 1 : 0) != 0;
    settings.espNames = readInt(L"Esp", L"names", defaults.espNames ? 1 : 0) != 0;
    settings.espHealth = readInt(L"Esp", L"health", defaults.espHealth ? 1 : 0) != 0;
    settings.espTeammates = readInt(L"Esp", L"teammates", defaults.espTeammates ? 1 : 0) != 0;

    settings.fovDeg = std::clamp(settings.fovDeg, 1, 45);
    settings.smoothing = std::clamp(settings.smoothing, 0, 100);
    if (!(settings.countsPerDegree >= 1.0f && settings.countsPerDegree <= 500.0f)) {
        settings.countsPerDegree = defaults.countsPerDegree;
        settings.calibrated = false;
    }
    if (settings.yawSign == 0.0f) {
        settings.yawSign = 1.0f;
    }
    if (settings.pitchSign == 0.0f) {
        settings.pitchSign = 1.0f;
    }
    if (!std::isfinite(settings.yawSign) || !std::isfinite(settings.pitchSign)) {
        settings.yawSign = 1.0f;
        settings.pitchSign = 1.0f;
    }
    if (!(std::isfinite(settings.aimHeightHead) && settings.aimHeightHead >= 0.0f
          && settings.aimHeightHead <= 90.0f)) {
        settings.aimHeightHead = defaults.aimHeightHead;
    }
    if (!(std::isfinite(settings.aimHeightChest) && settings.aimHeightChest >= 0.0f
          && settings.aimHeightChest <= 90.0f)) {
        settings.aimHeightChest = defaults.aimHeightChest;
    }
    if (!(std::isfinite(settings.rcsStrength) && settings.rcsStrength >= -2.0f
          && settings.rcsStrength <= 2.0f)) {
        settings.rcsStrength = defaults.rcsStrength;
    }
}

inline void save(const CheatSettings& settings) {
    const std::wstring path = filePath();
    auto writeInt = [&path](const wchar_t* section, const wchar_t* key, int value) {
        wchar_t buffer[32]{};
        std::swprintf(buffer, 32, L"%d", value);
        WritePrivateProfileStringW(section, key, buffer, path.c_str());
    };
    auto writeFloat = [&path](const wchar_t* section, const wchar_t* key, float value) {
        wchar_t buffer[32]{};
        std::swprintf(buffer, 32, L"%.4f", value);
        WritePrivateProfileStringW(section, key, buffer, path.c_str());
    };
    writeInt(L"Aimbot", L"enabled", settings.aimbotEnabled ? 1 : 0);
    writeInt(L"Aimbot", L"calibrated", settings.calibrated ? 1 : 0);
    writeInt(L"Aimbot", L"head", settings.aimHead ? 1 : 0);
    writeInt(L"Aimbot", L"fovCircle", settings.fovCircle ? 1 : 0);
    writeInt(L"Aimbot", L"fovDeg", settings.fovDeg);
    writeInt(L"Aimbot", L"smoothing", settings.smoothing);
    writeFloat(L"Aimbot", L"countsPerDegree", settings.countsPerDegree);
    writeFloat(L"Aimbot", L"yawSign", settings.yawSign);
    writeFloat(L"Aimbot", L"pitchSign", settings.pitchSign);
    writeFloat(L"Aimbot", L"aimHeightHead", settings.aimHeightHead);
    writeFloat(L"Aimbot", L"aimHeightChest", settings.aimHeightChest);
    writeInt(L"Aimbot", L"rcs", settings.rcsEnabled ? 1 : 0);
    writeFloat(L"Aimbot", L"rcsStrength", settings.rcsStrength);
    writeInt(L"Esp", L"enabled", settings.espEnabled ? 1 : 0);
    writeInt(L"Esp", L"boxes", settings.espBoxes ? 1 : 0);
    writeInt(L"Esp", L"names", settings.espNames ? 1 : 0);
    writeInt(L"Esp", L"health", settings.espHealth ? 1 : 0);
    writeInt(L"Esp", L"teammates", settings.espTeammates ? 1 : 0);
}

}
