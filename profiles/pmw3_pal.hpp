// Generated from the pinned release inputs. Do not edit by hand.
#pragma once

#include <cstdint>

namespace pmw3_trainer::profiles::pmw3_pal {
inline constexpr char kExecutable[] = "PMA_W32_M.exe";
inline constexpr char kSha256[] = "4dda14f6f4269b55e755c8debf252ee6703167408959abc264bbed1fbb4114a9";
inline constexpr std::uint16_t kMachine = 0x0000014C;
inline constexpr std::uint32_t kRequiredImageBase = 0x00400000;
inline constexpr std::uint32_t kSizeOfImage = 0x0161E000;
inline constexpr std::uint32_t kFileSize = 15388672;

// CT pointer paths and documented native entry points.
inline constexpr std::uint32_t kGameSingletonRva = 0x003CDF50;
inline constexpr std::uint32_t kPlayerRootRva = 0x003CDF3C;
inline constexpr std::uint32_t kPlayerPointerOffset = 0x00000024;
inline constexpr std::uint32_t kHealthRootOffset = 0x00000084;
inline constexpr std::uint32_t kHealthContainerOffset = 0x000000C4;
inline constexpr std::uint32_t kHpOffset = 0x00000940;
inline constexpr std::uint32_t kLivesOffset = 0x00000944;
inline constexpr std::uint32_t kPlayerUpdateRva = 0x00185590;
inline constexpr std::uint32_t kPlayerReadyOffset = 0x000007D4;
inline constexpr std::uint32_t kPlayerPowerUpIdOffset = 0x000007E0;
inline constexpr std::uint32_t kActivatePowerUpRva = 0x0017B270;
inline constexpr std::uint32_t kGameUpdateRva = 0x00183380;
inline constexpr std::uint32_t kSetLevelIndexRva = 0x00168160;
inline constexpr std::uint32_t kGameStateOffset = 0x000018E4;
inline constexpr std::uint32_t kCurrentLevelIndexOffset = 0x000018E8;
inline constexpr std::uint32_t kActiveWorldOffset = 0x000019E4;
inline constexpr std::uint32_t kGameplayState = 0x00000012;
inline constexpr std::uint32_t kLevelTableRva = 0x0039AEA8;
inline constexpr std::uint32_t kLevelRecordStride = 0x000000EC;
inline constexpr std::uint32_t kEngineReadinessRva = 0x001819B5;
inline constexpr std::uint32_t kFrontendWorldOffset = 0x000019E8;
inline constexpr std::uint32_t kWorldReadyOffset = 0x000021C4;
inline constexpr std::uint32_t kFrontendState = 0x0000001A;
inline constexpr std::uint32_t kLevelRecordCount = 0x0000002E;
inline constexpr std::uint32_t kD3DDeviceRva = 0x0043CB5C;
inline constexpr std::uint32_t kPresentParametersRva = 0x0043CCA4;
inline constexpr std::uint32_t kPresentHookRva = 0x0021AC69;
inline constexpr std::uint32_t kResetHookRva = 0x0021AD2F;
inline constexpr std::uint32_t kDeviceReleaseHookRva = 0x002138E7;
inline constexpr std::uint32_t kDeviceReleaseFailureAHookRva = 0x0021A309;
inline constexpr std::uint32_t kDeviceReleaseFailureBHookRva = 0x0021A387;
inline constexpr std::uint32_t kInputPollSiteRva = 0x002799C7;
inline constexpr std::uint32_t kInputPollFunctionRva = 0x002221B0;
inline constexpr std::uint32_t kInputControlSiteRva = 0x0022288B;

// Install checks use EnableStock. DisableOwned describes already-patched memory.
enum class AssertionPhase : std::uint8_t { EnableStock, DisableOwned };
struct CtAssertion {
    std::uint32_t rva;
    std::uint16_t entry_id;
    AssertionPhase phase;
    const char* expected_hex;
};
inline constexpr CtAssertion kCtAssertions[] = {
    {0x000D0672, 4, AssertionPhase::EnableStock, "75 09"},
    {0x0018586B, 7, AssertionPhase::EnableStock, "D9 9D DC 07 00 00"},
    {0x00185590, 100, AssertionPhase::EnableStock, "81 EC A0 00 00 00 53 55 56 8B E9"},
    {0x0017B270, 100, AssertionPhase::EnableStock, "83 EC 08 E9 93 5D EC FF"},
    {0x0018429A, 112, AssertionPhase::EnableStock, "D8 0D 3C 1B 73 00"},
    {0x000CE6CE, 104, AssertionPhase::EnableStock, "8B 8E 78 04 00 00"},
    {0x000CE6E4, 104, AssertionPhase::EnableStock, "E8 47 72 FB FF"},
    {0x0012EC98, 106, AssertionPhase::EnableStock, "B8 01 00 00 00 89 47 14"},
    {0x0012ECE3, 106, AssertionPhase::EnableStock, "39 AE E0 07 00 00 89 1D 9C DD 7C 00 75 13"},
    {0x0015BA6A, 106, AssertionPhase::EnableStock, "39 1D 9C DD 7C 00 75 06 FF 87 D0 00 00 00"},
    {0x0012ECE9, 106, AssertionPhase::DisableOwned, "89 05 9C DD 7C 00"},
    {0x0015BA1F, 108, AssertionPhase::EnableStock, "D9 86 78 04 00 00 8B 96 9C 01 00 00"},
    {0x0015BA55, 108, AssertionPhase::EnableStock, "E8 C6 DC 08 00"},
    {0x0015B6E3, 108, AssertionPhase::EnableStock, "8B 96 78 04 00 00 D9 87 DC 00 00 00"},
    {0x0015B6FC, 108, AssertionPhase::EnableStock, "E8 2F A2 F2 FF"},
    {0x00083383, 114, AssertionPhase::EnableStock, "8B 87 D0 00 00 00 3B C3 75 08 89 AE 14 04 00 00"},
    {0x000833A5, 114, AssertionPhase::EnableStock, "83 F8 02 75 0A C7 86 14 04 00 00 03 00 00 00"},
    {0x0008330A, 114, AssertionPhase::EnableStock, "8B 86 E0 07 00 00 B9 04 00 00 00 3B C1 DF E0 75 3B"},
    {0x0015C229, 1, AssertionPhase::EnableStock, "8B 15 F0 9C 79 00 8B 83 30 04 00 00"},
    {0x0015C210, 1, AssertionPhase::EnableStock, "8B 45 10 83 F8 03 56 57 89 4C 24 4C"},
    {0x0015D014, 1, AssertionPhase::EnableStock, "29 C2 55 00 14 C7 55 00 7D CC 55 00 81 CD 55 00"},
    {0x0033D554, 1, AssertionPhase::EnableStock, "D0 C1 55 00"},
    {0x00399678, 1, AssertionPhase::EnableStock, "00 00 A0 41 00 00 70 42"},
    {0x0015C8A6, 0, AssertionPhase::EnableStock, "D9 45 14 D8 1D 1C D2 75 00 DF E0 F6 C4 05 0F 8B AC 03 00 00"},
    {0x0015C8BA, 0, AssertionPhase::EnableStock, "8B 83 30 04 00 00 8B 48 48 8B 11 39 B2 40 05 00 00 0F 85 95 03 00 00"},
    {0x0015CF9F, 0, AssertionPhase::EnableStock, "A1 B0 DD 7C 00 85 C0 74 18 D9 45 14 D8 1D 1C D2 75 00 DF E0 F6 C4 05 7A 08"},
    {0x0015CF3D, 0, AssertionPhase::EnableStock, "53 8B CD E8 BB 20 FD FF"},
    {0x0015CFC0, 0, AssertionPhase::EnableStock, "A1 EC 9C 79 00 8B 8B 30 04 00 00 69 C0 08 01 00 00"},
    {0x00183380, 116, AssertionPhase::EnableStock, "6A FF 68 79 C7 71 00 64 A1 00 00 00 00 50"},
    {0x00168160, 116, AssertionPhase::EnableStock, "FF 25 A0 6F F5 00"},
    {0x0039AEA8, 116, AssertionPhase::EnableStock, "01 00 00 00 00 23 4D 61 69 6E 20 4C 65 76 65 6C 73 00"},
    {0x0039AF94, 116, AssertionPhase::EnableStock, "02 00 00 00 00 45 72 77 69 6E 73 5F 50 69 74 00"},
    {0x0039B080, 116, AssertionPhase::EnableStock, "03 00 00 00 00 4F 75 74 63 61 73 74 73 5F 4F 75 74 70 6F 73 74 5F 31 00"},
    {0x0039B16C, 116, AssertionPhase::EnableStock, "04 00 00 00 00 43 75 74 73 63 65 6E 65 54 65 73 74 32 00"},
    {0x0039B258, 116, AssertionPhase::EnableStock, "05 00 00 00 00 53 70 65 63 74 72 61 6C 5F 52 65 61 6C 6D 5F 31 00"},
    {0x0039B344, 116, AssertionPhase::EnableStock, "06 00 00 00 00 47 6F 67 65 6B 6B 61 5F 32 00"},
    {0x0039B430, 116, AssertionPhase::EnableStock, "07 00 00 00 00 53 70 65 63 74 72 61 6C 5F 52 65 61 6C 6D 5F 32 00"},
    {0x0039B51C, 116, AssertionPhase::EnableStock, "08 00 00 00 00 4D 6F 75 6E 74 61 69 6E 73 5F 31 00"},
    {0x0039B608, 116, AssertionPhase::EnableStock, "09 00 00 00 00 4D 6F 75 6E 74 61 69 6E 73 5F 32 00"},
    {0x0039B6F4, 116, AssertionPhase::EnableStock, "0A 00 00 00 00 47 6F 67 65 6B 6B 61 5F 33 00"},
    {0x0039B7E0, 116, AssertionPhase::EnableStock, "0B 00 00 00 00 4F 75 74 63 61 73 74 73 5F 4F 75 74 70 6F 73 74 5F 32 00"},
    {0x0039B8CC, 116, AssertionPhase::EnableStock, "0C 00 00 00 00 4F 75 74 63 61 73 74 73 5F 54 6F 63 6D 61 6E 00"},
    {0x0039B9B8, 116, AssertionPhase::EnableStock, "0D 00 00 00 00 4D 6F 75 6E 74 61 69 6E 73 5F 33 00"},
    {0x0039BAA4, 116, AssertionPhase::EnableStock, "0E 00 00 00 00 47 6F 65 6E 5F 31 00"},
    {0x0039BB90, 116, AssertionPhase::EnableStock, "0F 00 00 00 00 47 6F 65 6E 5F 32 00"},
    {0x0039BC7C, 116, AssertionPhase::EnableStock, "10 00 00 00 00 53 70 65 63 74 72 61 6C 5F 52 65 61 6C 6D 5F 33 00"},
    {0x0039BD68, 116, AssertionPhase::EnableStock, "11 00 00 00 00 41 6E 63 69 65 6E 74 5F 54 65 6D 70 6C 65 00"},
    {0x0039BE54, 116, AssertionPhase::EnableStock, "01 00 00 00 00 23 54 65 73 74 20 4C 65 76 65 6C 73 00"},
    {0x0039BF40, 116, AssertionPhase::EnableStock, "12 00 00 00 01 54 65 73 74 4D 61 7A 65 32 39 00"},
    {0x0039C02C, 116, AssertionPhase::EnableStock, "13 00 00 00 01 54 65 73 74 4D 61 7A 65 32 36 00"},
    {0x0039C118, 116, AssertionPhase::EnableStock, "14 00 00 00 01 54 65 73 74 4D 61 7A 65 33 32 00"},
    {0x0039C204, 116, AssertionPhase::EnableStock, "15 00 00 00 01 54 65 73 74 4D 61 7A 65 30 33 00"},
    {0x0039C2F0, 116, AssertionPhase::EnableStock, "16 00 00 00 01 54 65 73 74 4D 61 7A 65 30 36 00"},
    {0x0039C3DC, 116, AssertionPhase::EnableStock, "17 00 00 00 01 54 65 73 74 4D 61 7A 65 32 33 00"},
    {0x0039C4C8, 116, AssertionPhase::EnableStock, "18 00 00 00 01 54 65 73 74 4D 61 7A 65 30 39 00"},
    {0x0039C5B4, 116, AssertionPhase::EnableStock, "19 00 00 00 01 54 65 73 74 4D 61 7A 65 30 38 00"},
    {0x0039C6A0, 116, AssertionPhase::EnableStock, "1A 00 00 00 01 54 65 73 74 4D 61 7A 65 31 32 00"},
    {0x0039C78C, 116, AssertionPhase::EnableStock, "1B 00 00 00 01 54 65 73 74 4D 61 7A 65 33 34 00"},
    {0x0039C878, 116, AssertionPhase::EnableStock, "1C 00 00 00 01 54 65 73 74 4D 61 7A 65 31 33 00"},
    {0x0039C964, 116, AssertionPhase::EnableStock, "1D 00 00 00 01 54 65 73 74 4D 61 7A 65 32 38 00"},
    {0x0039CA50, 116, AssertionPhase::EnableStock, "1E 00 00 00 01 54 65 73 74 4D 61 7A 65 32 37 00"},
    {0x0039CB3C, 116, AssertionPhase::EnableStock, "1F 00 00 00 01 54 65 73 74 4D 61 7A 65 32 32 00"},
    {0x0039CC28, 116, AssertionPhase::EnableStock, "20 00 00 00 01 54 65 73 74 4D 61 7A 65 31 36 00"},
    {0x0039CD14, 116, AssertionPhase::EnableStock, "21 00 00 00 01 54 65 73 74 4D 61 7A 65 31 37 00"},
    {0x0039CE00, 116, AssertionPhase::EnableStock, "22 00 00 00 01 54 65 73 74 4D 61 7A 65 33 33 00"},
    {0x0039CEEC, 116, AssertionPhase::EnableStock, "23 00 00 00 01 54 65 73 74 4D 61 7A 65 30 34 00"},
    {0x0039CFD8, 116, AssertionPhase::EnableStock, "24 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 32 36 00"},
    {0x0039D0C4, 116, AssertionPhase::EnableStock, "25 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 30 36 00"},
    {0x0039D1B0, 116, AssertionPhase::EnableStock, "26 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 30 38 00"},
    {0x0039D29C, 116, AssertionPhase::EnableStock, "27 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 33 34 00"},
    {0x0039D388, 116, AssertionPhase::EnableStock, "28 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 32 32 00"},
    {0x0039D474, 116, AssertionPhase::EnableStock, "29 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 31 37 00"},
    {0x0039D560, 116, AssertionPhase::EnableStock, "2A 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 33 33 00"},
    {0x0039D64C, 116, AssertionPhase::EnableStock, "2B 00 00 00 00 4D 75 73 65 75 6D 00"},
    {0x0039D738, 116, AssertionPhase::EnableStock, "2C 00 00 00 00 50 4D 57 33 46 72 6F 6E 74 45 6E 64 00"},
    {0x0039D824, 116, AssertionPhase::EnableStock, "2D 00 00 00 00 00"},
};

// Release selector labels and native table identity; generated from the same pinned inputs.
struct LevelRecord { std::uint32_t id; const char* world; const char* label; std::uint8_t flag; };
inline constexpr LevelRecord kLevelRecords[] = {
    {1, "#Main Levels", nullptr, 0},
    {2, "Erwins_Pit", "Bot Boneyard (ID 2)", 0},
    {3, "Outcasts_Outpost_1", "Banni Wastelands (ID 3)", 0},
    {4, "CutsceneTest2", "Erwin's Lab Cutscene (ID 4)", 0},
    {5, "Spectral_Realm_1", "The Spectral Cliffs (ID 5)", 0},
    {6, "Gogekka_2", "Gogekka Central (ID 6)", 0},
    {7, "Spectral_Realm_2", "The Spectral Vale (ID 7)", 0},
    {8, "Mountains_1", "Zephyr Heights (ID 8)", 0},
    {9, "Mountains_2", "Ancient Catacombs (ID 9)", 0},
    {10, "Gogekka_3", "Gogekka Heights (ID 10)", 0},
    {11, "Outcasts_Outpost_2", "Banni Canyon (ID 11)", 0},
    {12, "Outcasts_Tocman", "Toc-Man Battle (ID 12)", 0},
    {13, "Mountains_3", "Cragstone Bridge (ID 13)", 0},
    {14, "Goen_1", "Erwin's Fortress (ID 14)", 0},
    {15, "Goen_2", "Dungen Gunden (ID 15)", 0},
    {16, "Spectral_Realm_3", "The Spectral Zenith (ID 16)", 0},
    {17, "Ancient_Temple", "Shadow Temple (ID 17)", 0},
    {1, "#Test Levels", nullptr, 0},
    {18, "TestMaze29", "Maze Game 29 (ID 18)", 1},
    {19, "TestMaze26", "Maze Game 26 (ID 19)", 1},
    {20, "TestMaze32", "Maze Game 32 (ID 20)", 1},
    {21, "TestMaze03", "Maze Game 03 (ID 21)", 1},
    {22, "TestMaze06", "Maze Game 06 (ID 22)", 1},
    {23, "TestMaze23", "Maze Game 23 (ID 23)", 1},
    {24, "TestMaze09", "Maze Game 09 (ID 24)", 1},
    {25, "TestMaze08", "Maze Game 08 (ID 25)", 1},
    {26, "TestMaze12", "Maze Game 12 (ID 26)", 1},
    {27, "TestMaze34", "Maze Game 34 (ID 27)", 1},
    {28, "TestMaze13", "Maze Game 13 (ID 28)", 1},
    {29, "TestMaze28", "Maze Game 28 (ID 29)", 1},
    {30, "TestMaze27", "Maze Game 27 (ID 30)", 1},
    {31, "TestMaze22", "Maze Game 22 (ID 31)", 1},
    {32, "TestMaze16", "Maze Game 16 (ID 32)", 1},
    {33, "TestMaze17", "Maze Game 17 (ID 33)", 1},
    {34, "TestMaze33", "Maze Game 33 (ID 34)", 1},
    {35, "TestMaze04", "Maze Game 04 (ID 35)", 1},
    {36, "MultiMaze26", nullptr, 1},
    {37, "MultiMaze06", nullptr, 1},
    {38, "MultiMaze08", nullptr, 1},
    {39, "MultiMaze34", nullptr, 1},
    {40, "MultiMaze22", nullptr, 1},
    {41, "MultiMaze17", nullptr, 1},
    {42, "MultiMaze33", nullptr, 1},
    {43, "Museum", "Namco Museum Test (ID 43)", 0},
    {44, "PMW3FrontEnd", "*FrontEndErwinsPit (ID 44)", 0},
    {45, "", nullptr, 0},
};

// Live-identity spans: stock bytes the trainer or its planned backends will own.
// They are the EnableStock CT assertions, the whole instructions covered by CT code
// writes, and the whole instructions covered by the planned level-loading entry hooks.
struct LiveSpan {
    std::uint32_t rva;
    const char* owner;
    const char* expected_hex;
};
inline constexpr LiveSpan kOwnedLiveSpans[] = {
    {0x000D0672, "CT entry 4 assertion", "75 09"},
    {0x0018586B, "CT entry 7 assertion", "D9 9D DC 07 00 00"},
    {0x00185590, "CT entry 100 assertion", "81 EC A0 00 00 00 53 55 56 8B E9"},
    {0x0017B270, "CT entry 100 assertion", "83 EC 08 E9 93 5D EC FF"},
    {0x0018429A, "CT entry 112 assertion", "D8 0D 3C 1B 73 00"},
    {0x000CE6CE, "CT entry 104 assertion", "8B 8E 78 04 00 00"},
    {0x000CE6E4, "CT entry 104 assertion", "E8 47 72 FB FF"},
    {0x0012EC98, "CT entry 106 assertion", "B8 01 00 00 00 89 47 14"},
    {0x0012ECE3, "CT entry 106 assertion", "39 AE E0 07 00 00 89 1D 9C DD 7C 00 75 13"},
    {0x0015BA6A, "CT entry 106 assertion", "39 1D 9C DD 7C 00 75 06 FF 87 D0 00 00 00"},
    {0x0015BA1F, "CT entry 108 assertion", "D9 86 78 04 00 00 8B 96 9C 01 00 00"},
    {0x0015BA55, "CT entry 108 assertion", "E8 C6 DC 08 00"},
    {0x0015B6E3, "CT entry 108 assertion", "8B 96 78 04 00 00 D9 87 DC 00 00 00"},
    {0x0015B6FC, "CT entry 108 assertion", "E8 2F A2 F2 FF"},
    {0x00083383, "CT entry 114 assertion", "8B 87 D0 00 00 00 3B C3 75 08 89 AE 14 04 00 00"},
    {0x000833A5, "CT entry 114 assertion", "83 F8 02 75 0A C7 86 14 04 00 00 03 00 00 00"},
    {0x0008330A, "CT entry 114 assertion", "8B 86 E0 07 00 00 B9 04 00 00 00 3B C1 DF E0 75 3B"},
    {0x0015C229, "CT entry 1 assertion", "8B 15 F0 9C 79 00 8B 83 30 04 00 00"},
    {0x0015C210, "CT entry 1 assertion", "8B 45 10 83 F8 03 56 57 89 4C 24 4C"},
    {0x0015D014, "CT entry 1 assertion", "29 C2 55 00 14 C7 55 00 7D CC 55 00 81 CD 55 00"},
    {0x0033D554, "CT entry 1 assertion", "D0 C1 55 00"},
    {0x00399678, "CT entry 1 assertion", "00 00 A0 41 00 00 70 42"},
    {0x0015C8A6, "CT entry 0 assertion", "D9 45 14 D8 1D 1C D2 75 00 DF E0 F6 C4 05 0F 8B AC 03 00 00"},
    {0x0015C8BA, "CT entry 0 assertion", "8B 83 30 04 00 00 8B 48 48 8B 11 39 B2 40 05 00 00 0F 85 95 03 00 00"},
    {0x0015CF9F, "CT entry 0 assertion", "A1 B0 DD 7C 00 85 C0 74 18 D9 45 14 D8 1D 1C D2 75 00 DF E0 F6 C4 05 7A 08"},
    {0x0015CF3D, "CT entry 0 assertion", "53 8B CD E8 BB 20 FD FF"},
    {0x0015CFC0, "CT entry 0 assertion", "A1 EC 9C 79 00 8B 8B 30 04 00 00 69 C0 08 01 00 00"},
    {0x00183380, "CT entry 116 assertion", "6A FF 68 79 C7 71 00 64 A1 00 00 00 00 50"},
    {0x00168160, "CT entry 116 assertion", "FF 25 A0 6F F5 00"},
    {0x0039AEA8, "CT entry 116 assertion", "01 00 00 00 00 23 4D 61 69 6E 20 4C 65 76 65 6C 73 00"},
    {0x0039AF94, "CT entry 116 assertion", "02 00 00 00 00 45 72 77 69 6E 73 5F 50 69 74 00"},
    {0x0039B080, "CT entry 116 assertion", "03 00 00 00 00 4F 75 74 63 61 73 74 73 5F 4F 75 74 70 6F 73 74 5F 31 00"},
    {0x0039B16C, "CT entry 116 assertion", "04 00 00 00 00 43 75 74 73 63 65 6E 65 54 65 73 74 32 00"},
    {0x0039B258, "CT entry 116 assertion", "05 00 00 00 00 53 70 65 63 74 72 61 6C 5F 52 65 61 6C 6D 5F 31 00"},
    {0x0039B344, "CT entry 116 assertion", "06 00 00 00 00 47 6F 67 65 6B 6B 61 5F 32 00"},
    {0x0039B430, "CT entry 116 assertion", "07 00 00 00 00 53 70 65 63 74 72 61 6C 5F 52 65 61 6C 6D 5F 32 00"},
    {0x0039B51C, "CT entry 116 assertion", "08 00 00 00 00 4D 6F 75 6E 74 61 69 6E 73 5F 31 00"},
    {0x0039B608, "CT entry 116 assertion", "09 00 00 00 00 4D 6F 75 6E 74 61 69 6E 73 5F 32 00"},
    {0x0039B6F4, "CT entry 116 assertion", "0A 00 00 00 00 47 6F 67 65 6B 6B 61 5F 33 00"},
    {0x0039B7E0, "CT entry 116 assertion", "0B 00 00 00 00 4F 75 74 63 61 73 74 73 5F 4F 75 74 70 6F 73 74 5F 32 00"},
    {0x0039B8CC, "CT entry 116 assertion", "0C 00 00 00 00 4F 75 74 63 61 73 74 73 5F 54 6F 63 6D 61 6E 00"},
    {0x0039B9B8, "CT entry 116 assertion", "0D 00 00 00 00 4D 6F 75 6E 74 61 69 6E 73 5F 33 00"},
    {0x0039BAA4, "CT entry 116 assertion", "0E 00 00 00 00 47 6F 65 6E 5F 31 00"},
    {0x0039BB90, "CT entry 116 assertion", "0F 00 00 00 00 47 6F 65 6E 5F 32 00"},
    {0x0039BC7C, "CT entry 116 assertion", "10 00 00 00 00 53 70 65 63 74 72 61 6C 5F 52 65 61 6C 6D 5F 33 00"},
    {0x0039BD68, "CT entry 116 assertion", "11 00 00 00 00 41 6E 63 69 65 6E 74 5F 54 65 6D 70 6C 65 00"},
    {0x0039BE54, "CT entry 116 assertion", "01 00 00 00 00 23 54 65 73 74 20 4C 65 76 65 6C 73 00"},
    {0x0039BF40, "CT entry 116 assertion", "12 00 00 00 01 54 65 73 74 4D 61 7A 65 32 39 00"},
    {0x0039C02C, "CT entry 116 assertion", "13 00 00 00 01 54 65 73 74 4D 61 7A 65 32 36 00"},
    {0x0039C118, "CT entry 116 assertion", "14 00 00 00 01 54 65 73 74 4D 61 7A 65 33 32 00"},
    {0x0039C204, "CT entry 116 assertion", "15 00 00 00 01 54 65 73 74 4D 61 7A 65 30 33 00"},
    {0x0039C2F0, "CT entry 116 assertion", "16 00 00 00 01 54 65 73 74 4D 61 7A 65 30 36 00"},
    {0x0039C3DC, "CT entry 116 assertion", "17 00 00 00 01 54 65 73 74 4D 61 7A 65 32 33 00"},
    {0x0039C4C8, "CT entry 116 assertion", "18 00 00 00 01 54 65 73 74 4D 61 7A 65 30 39 00"},
    {0x0039C5B4, "CT entry 116 assertion", "19 00 00 00 01 54 65 73 74 4D 61 7A 65 30 38 00"},
    {0x0039C6A0, "CT entry 116 assertion", "1A 00 00 00 01 54 65 73 74 4D 61 7A 65 31 32 00"},
    {0x0039C78C, "CT entry 116 assertion", "1B 00 00 00 01 54 65 73 74 4D 61 7A 65 33 34 00"},
    {0x0039C878, "CT entry 116 assertion", "1C 00 00 00 01 54 65 73 74 4D 61 7A 65 31 33 00"},
    {0x0039C964, "CT entry 116 assertion", "1D 00 00 00 01 54 65 73 74 4D 61 7A 65 32 38 00"},
    {0x0039CA50, "CT entry 116 assertion", "1E 00 00 00 01 54 65 73 74 4D 61 7A 65 32 37 00"},
    {0x0039CB3C, "CT entry 116 assertion", "1F 00 00 00 01 54 65 73 74 4D 61 7A 65 32 32 00"},
    {0x0039CC28, "CT entry 116 assertion", "20 00 00 00 01 54 65 73 74 4D 61 7A 65 31 36 00"},
    {0x0039CD14, "CT entry 116 assertion", "21 00 00 00 01 54 65 73 74 4D 61 7A 65 31 37 00"},
    {0x0039CE00, "CT entry 116 assertion", "22 00 00 00 01 54 65 73 74 4D 61 7A 65 33 33 00"},
    {0x0039CEEC, "CT entry 116 assertion", "23 00 00 00 01 54 65 73 74 4D 61 7A 65 30 34 00"},
    {0x0039CFD8, "CT entry 116 assertion", "24 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 32 36 00"},
    {0x0039D0C4, "CT entry 116 assertion", "25 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 30 36 00"},
    {0x0039D1B0, "CT entry 116 assertion", "26 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 30 38 00"},
    {0x0039D29C, "CT entry 116 assertion", "27 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 33 34 00"},
    {0x0039D388, "CT entry 116 assertion", "28 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 32 32 00"},
    {0x0039D474, "CT entry 116 assertion", "29 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 31 37 00"},
    {0x0039D560, "CT entry 116 assertion", "2A 00 00 00 01 4D 75 6C 74 69 4D 61 7A 65 33 33 00"},
    {0x0039D64C, "CT entry 116 assertion", "2B 00 00 00 00 4D 75 73 65 75 6D 00"},
    {0x0039D738, "CT entry 116 assertion", "2C 00 00 00 00 50 4D 57 33 46 72 6F 6E 74 45 6E 64 00"},
    {0x0039D824, "CT entry 116 assertion", "2D 00 00 00 00 00"},
    {0x000D0672, "CT 4: Disable damage write", "75 09"},
    {0x0018586B, "CT 7: Infinite Powerup Duration write", "D9 9D DC 07 00 00"},
    {0x00185590, "CT 100: Give Power-Up write", "81 EC A0 00 00 00"},
    {0x0018429A, "CT 112: Super Speed write", "D8 0D 3C 1B 73 00"},
    {0x000CE6CE, "CT 104: Super Jump write", "8B 8E 78 04 00 00"},
    {0x0012ECE9, "CT 106: Infinite Bouncing write", "89 1D 9C DD 7C 00"},
    {0x0015BA1F, "CT 108: Super Bounce write", "D9 86 78 04 00 00"},
    {0x0015B6E3, "CT 108: Super Bounce write", "8B 96 78 04 00 00"},
    {0x00083383, "CT 114: Always Strongest Bounce write", "8B 87 D0 00 00 00"},
    {0x0015C229, "CT 1: Instant Rev Roll Charging write", "8B 15 F0 9C 79 00"},
    {0x0015C8B4, "CT 0: Infinite Rev Roll Time write", "0F 8B AC 03 00 00"},
    {0x0015CFA6, "CT 0: Infinite Rev Roll Time write", "74 18"},
    {0x00183380, "CT 116: Change level write", "6A FF 68 79 C7 71 00"},
    {0x002783A0, "Reservation setup entry", "FF 25 F4 81 F5 00"},
    {0x0022A7E0, "Reservation allocation entry", "E9 C6 83 02 00"},
    {0x0023C960, "Sector visibility entry", "81 EC 9C 00 00 00"},
    {0x00183380, "Game Update entry", "6A FF 68 79 C7 71 00"},
    {0x00088160, "Player ground query entry", "83 EC 10 56 8B F1"},
    {0x0023D100, "Sector pin entry", "8B 44 24 04 85 C0"},
    {0x00226B40, "Pool free space entry", "FF 25 44 71 F5 00"},
    {0x002234E0, "Pool enable entry", "FF 25 CC 78 F5 00"},
    {0x001819B5, "Frontend/world readiness contract", "8B 85 E8 19 00 00 83 B8 C4 21 00 00 01"},
    {0x0021AC62, "Final Present boundary", "A1 5C CB 83 00 8B 08 6A 00 6A 00 6A 00 6A 00 50 FF 51 44"},
    {0x0021AD28, "Reset boundary and result test", "A1 5C CB 83 00 8B 08 68 A4 CC 83 00 50 FF 51 40 85 C0"},
    {0x002138D5, "Normal device Release loop", "A1 5C CB 83 00 85 C0 74 16 EB 05 A1 5C CB 83 00 8B 08 50 FF 51 08 85 C0 75 F1 A3 5C CB 83 00"},
    {0x0021A302, "First creation-failure device Release loop", "A1 5C CB 83 00 8B 10 50 FF 52 08 85 C0 75 F1 A3 5C CB 83 00"},
    {0x0021A380, "Second creation-failure device Release loop", "A1 5C CB 83 00 8B 08 50 FF 51 08 85 C0 75 F1 A3 5C CB 83 00"},
    {0x002799C0, "Input polling call context", "8B 15 34 CA 87 00 52 E8 E4 87 FA FF 8B 0D 38 CA 87 00"},
    {0x002221B0, "Poll entry calls DirectInput polling", "83 EC 24 E8 38 B3 FF FF"},
    {0x0022288B, "Completed mapped control boundary", "8B 74 24 30 8B 44 24 24 8B 48 04"},
    {0x0022271D, "Mapped value and timer contract", "8B 46 14 D9 44 24 38 3B C1"},
    {0x00222854, "Neutral control fields and edge contract", "8B 46 28 D8 46 34 8B 56 2C 40 D9 5E 34 89 4E 24 89 56 30 89 4E 2C 89 46 28 89 4E 18"},
};

// Known sites owned by separate tools. A difference is reported, not treated as a conflict.
inline constexpr LiveSpan kKnownExternalSites[] = {
    {0x0026ECC0, "FPS fix ASI", "51 56 8B F1 8B 46 10"},
};
}  // namespace pmw3_trainer::profiles::pmw3_pal
