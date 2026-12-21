#pragma once

#include <cstdint>

namespace offsets {

inline constexpr const char* kSigLocalPlayerController = "48 8B 05 ? ? ? ? 41 89 BE";
inline constexpr const char* kSigGameEntitySystem = "48 8B 1D ? ? ? ? 48 89 1D ? ? ? ?";
inline constexpr const char* kSigWorldToProjectionMatrix = "48 8D 0D ? ? ? ? 48 C1 E0 06";
inline constexpr const char* kSigTraceShape =
    "48 89 54 24 10 48 89 4C 24 08 55 53 56 57 41 54 41 56 41 57 48 8D AC 24 F0 DB FF FF";
inline constexpr const char* kSigGameRules =
    "48 8B 1D ? ? ? ? 48 8D 54 24 ? 0F 28 D0 48 8D 4C 24 ?";

inline constexpr std::uint32_t kRvaGameEntitySystemFallback = 0x27130E8;

inline constexpr std::uint32_t kM_hPlayerPawn = 0x92C;
inline constexpr std::uint32_t kM_iszPlayerName = 0x6FC;
inline constexpr std::uint32_t kM_bIsLocalPlayerController = 0x790;

inline constexpr std::uint32_t kM_iTeamNum = 0x3E7;
inline constexpr std::uint32_t kM_iTeamNumFallback = 0x377;
inline constexpr std::uint32_t kM_iHealth = 0x34C;
inline constexpr std::uint32_t kM_lifeState = 0x354;
inline constexpr std::uint32_t kM_pGameSceneNode = 0x330;
inline constexpr std::uint32_t kM_vecAbsOrigin = 0xC8;
inline constexpr std::uint32_t kM_bDormant = 0x103;
inline constexpr std::uint32_t kM_pGameModeRules = 0xDA0;
inline constexpr std::uint32_t kM_pGameModeRulesLegacy = 0xD98;

inline constexpr std::uint32_t kM_pCameraServices = 0x1328;
inline constexpr std::uint32_t kCameraViewPunchAngle = 0x48;
inline constexpr std::uint32_t kM_iShotsFired = 0x1EB4;
inline constexpr std::uint32_t kM_pAimPunchServices = 0x1598;
inline constexpr std::uint32_t kAimPunchPredictable = 0x50;
inline constexpr std::uint32_t kAimPunchUnpredictable = 0xA4;
inline constexpr std::uint32_t kBoneArrayPtr = 0x1C0;
inline constexpr std::uint32_t kBoneStride = 0x20;
inline constexpr std::uint32_t kHeadBoneIndex = 6;

inline constexpr std::uint32_t kM_vecViewOffset = 0xF60;
inline constexpr std::uint32_t kM_vecViewOffsetX = 0xF70;
inline constexpr std::uint32_t kM_vecViewOffsetY = 0xF78;
inline constexpr std::uint32_t kM_vecViewOffsetZ = 0xF80;

inline constexpr std::uint32_t kEntityListOffset = 0x10;
inline constexpr std::uint32_t kIdentityStride = 0x70;
inline constexpr std::uint32_t kChunkSize = 512;
inline constexpr std::uint32_t kIdentityHandleOffset = 0x10;
inline constexpr std::uint32_t kMaxEntities = 32768;

inline constexpr float kPlayerBoxHeight = 72.0f;
inline constexpr float kHeadAimHeight = 66.0f;
inline constexpr float kChestAimHeight = 42.0f;
inline constexpr float kEyeHeightFallback = 64.0f;

}
