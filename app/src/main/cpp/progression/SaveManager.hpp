#pragma once

#include "audio/BeatMap.hpp"
#include "core/GameState.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace neon {

struct VehicleColorCustomization {
    uint32_t primaryRgba = 0x161930FFu;
    uint32_t trimRgba = 0xFF007FFFu;
    uint32_t rimRgba = 0x00F0FFFFu;
    uint32_t trailRgba = 0x00F0FFFFu;
};

struct EquippedLoadout {
    std::string vehicleId = "vector84";
    std::string mapId = "outrun_sunset";
    std::string paletteId = "outrun_classic";
    VehicleColorCustomization vehicleColors{};
};

struct ProfileSettings {
    ControlScheme controlScheme = ControlScheme::Swipe;
    float swipeSensitivity = 1.0f;
    int32_t latencyMs = 0;
    float masterVol = 0.85f;
    float sfxVol = 0.90f;
    GraphicsTier graphicsTier = GraphicsTier::High;
    bool showFps = true;
};

struct TrackHighScore {
    uint64_t bestScore = 0;
    std::string bestRank = "D";
    uint32_t maxCombo = 0;
    float bestAccuracy = 0.0f;
};

struct PlayerProfile {
    uint32_t schemaVersion = 1;
    uint64_t credits = 0;
    uint64_t xp = 0;
    uint32_t level = 1;
    std::vector<std::string> unlockedVehicles{"vector84"};
    std::vector<std::string> unlockedMaps{"outrun_sunset"};
    std::vector<std::string> unlockedPalettes{"outrun_classic"};
    EquippedLoadout equipped{};
    ProfileSettings settings{};
    std::unordered_map<std::string, TrackHighScore> highScores;
    std::vector<std::string> recentYouTubeUrls;
};

/// Stub interface for Phase 5 atomic JSON persistence (`profile.json.tmp` -> `profile.json`)
/// and BeatMap cache (`cacheDir/beatmaps/<hash>.json`).
class SaveManager {
public:
    static constexpr std::size_t kMaxRecentYouTubeUrls = 15;

    virtual ~SaveManager() = default;

    virtual bool init(const std::string& internalDataDir, const std::string& cacheDir) = 0;
    virtual bool load(PlayerProfile& outProfile) = 0;
    virtual bool saveAtomic(const PlayerProfile& profile) = 0;
    virtual bool resetProfile(PlayerProfile& outFreshProfile) = 0;

    virtual bool cacheBeatMap(const BeatMap& beatMap) = 0;
    virtual bool loadCachedBeatMap(const std::string& trackHash, BeatMap& outBeatMap) = 0;
};

}  // namespace neon
