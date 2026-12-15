#pragma once

#include "audio/BeatMap.hpp"
#include "core/GameState.hpp"

#include <cstddef>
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
    std::vector<std::string> recentTrackHashes;
    std::vector<std::string> clearedBuiltInTracks;
    std::vector<RecentLocalTrack> recentLocalTracks;
};

/// Atomic JSON persistence (`profile.json.tmp` -> `profile.json`) and
/// path-sanitized BeatMap cache (`<cacheDir>/beatmaps/<safeHash>.json`).
class SaveManager {
public:
    static constexpr std::size_t kMaxRecentYouTubeUrls = 15;
    static constexpr std::size_t kMaxRecentLocalTracks = 15;
    static constexpr std::size_t kMaxRecentTrackHashes = 3;
    static constexpr uint32_t kCurrentSchemaVersion = 1;

    SaveManager() noexcept = default;
    ~SaveManager() = default;

    /// Initializes internal data and cache directories and prepares `profile.json` path.
    bool init(const std::string& internalDataDir, const std::string& cacheDir);

    /// Loads `profile.json`, validates schemaVersion == 1, and sanitizes all fields.
    /// Resets `outProfile` to defaults and returns false if missing or corrupt.
    bool load(PlayerProfile& outProfile);

    /// Atomically writes `profile` via `profile.json.tmp` + flush/close + rename.
    bool saveAtomic(const PlayerProfile& profile);

    /// Resets `outFreshProfile` to clean defaults and atomically persists it.
    bool resetProfile(PlayerProfile& outFreshProfile);

    /// Caches a BeatMap under `<cacheDir>/beatmaps/<safeHash>.json`.
    bool cacheBeatMap(const BeatMap& beatMap);

    /// Loads a cached BeatMap by `trackHash` (sanitized against path traversal).
    bool loadCachedBeatMap(const std::string& trackHash, BeatMap& outBeatMap);

    bool isInitialized() const noexcept { return initialized_; }
    const std::string& profilePath() const noexcept { return profilePath_; }

    /// Clamps settings, validates equipped/unlocked items, enforces caps, and fixes invalid values.
    static void sanitizeProfile(PlayerProfile& profile);

    /// Inserts `url` at the front of `recentYouTubeUrls`, deduplicating and capping at 15.
    static void pushRecentYouTubeUrl(PlayerProfile& profile, const std::string& url);

    /// Inserts `track` at the front of `recentLocalTracks`, deduplicating and capping at 15.
    static void pushRecentLocalTrack(PlayerProfile& profile, const RecentLocalTrack& track);

    /// Records `trackHash` at the front of the 3-run `recentTrackHashes` sliding history.
    static void pushRecentTrackHash(PlayerProfile& profile, const std::string& trackHash);

private:
    std::string internalDataDir_;
    std::string cacheDir_;
    std::string profilePath_;
    bool initialized_ = false;
};

}  // namespace neon
