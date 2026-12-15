#include "progression/ProgressionSystem.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace neon {

namespace {

bool containsString(const std::vector<std::string>& list, std::string_view target) noexcept {
    for (const auto& item : list) {
        if (item == target) {
            return true;
        }
    }
    return false;
}

bool tryUnlockCatalogItem(PlayerProfile& profile,
                          std::vector<std::string>& unlockedList,
                          const char* stringId,
                          uint32_t cost) {
    if (!stringId || stringId[0] == '\0') {
        return false;
    }
    if (containsString(unlockedList, stringId)) {
        return true;
    }
    if (cost == 0u) {
        unlockedList.emplace_back(stringId);
        return true;
    }
    if (profile.credits < static_cast<uint64_t>(cost)) {
        return false;
    }
    profile.credits -= static_cast<uint64_t>(cost);
    unlockedList.emplace_back(stringId);
    return true;
}

bool tryEquipCatalogItem(const std::vector<std::string>& unlockedList,
                         std::string& equippedField,
                         const char* stringId,
                         uint32_t cost) {
    if (!stringId || stringId[0] == '\0') {
        return false;
    }
    if (cost > 0u && !containsString(unlockedList, stringId)) {
        return false;
    }
    equippedField = stringId;
    return true;
}

uint32_t roundNonNegToU32(double value) noexcept {
    if (!std::isfinite(value) || value <= 0.0) {
        return 0u;
    }
    const double maxU32 = static_cast<double>(std::numeric_limits<uint32_t>::max());
    if (value >= maxU32) {
        return std::numeric_limits<uint32_t>::max();
    }
    const long long rounded = std::llround(value);
    return rounded <= 0 ? 0u : static_cast<uint32_t>(rounded);
}

}  // namespace

RankGrade ProgressionSystem::computeRank(float accuracyRatio,
                                         uint32_t obstacleHits) const noexcept {
    const float a = std::isfinite(accuracyRatio) ? std::clamp(accuracyRatio, 0.0f, 1.0f) : 0.0f;
    if (a >= 0.98f && obstacleHits == 0u) {
        return RankGrade::SPlus;
    }
    if (a >= 0.92f) {
        return RankGrade::S;
    }
    if (a >= 0.82f) {
        return RankGrade::A;
    }
    if (a >= 0.70f) {
        return RankGrade::B;
    }
    if (a >= 0.55f) {
        return RankGrade::C;
    }
    return RankGrade::D;
}

float ProgressionSystem::rankMultiplier(RankGrade rank) const noexcept {
    switch (rank) {
        case RankGrade::SPlus: return 1.35f;
        case RankGrade::S:     return 1.20f;
        case RankGrade::A:     return 1.10f;
        case RankGrade::B:     return 1.00f;
        case RankGrade::C:     return 0.90f;
        case RankGrade::D:     return 0.75f;
    }
    return 0.75f;
}

uint64_t ProgressionSystem::xpRequiredForLevel(uint32_t level) noexcept {
    const uint32_t safeLevel = std::max<uint32_t>(1u, level);
    const double raw = 450.0 * std::pow(static_cast<double>(safeLevel), 1.30);
    if (!std::isfinite(raw) || raw < 1.0) {
        return 450ULL;
    }
    return static_cast<uint64_t>(std::llround(raw));
}

RewardBreakdown ProgressionSystem::evaluateRun(const RunSummaryInput& input) const noexcept {
    RewardBreakdown out{};

    const double safePlayedSec =
        (std::isfinite(input.songPlayedSec) && input.songPlayedSec > 0.0) ? input.songPlayedSec
                                                                          : 0.0;
    const double d = std::clamp(safePlayedSec / 180.0, 0.15, 2.0);

    const uint32_t denom = std::max<uint32_t>(1u, input.totalOrbs);
    const double rawAccuracy =
        (static_cast<double>(input.perfects) + 0.6 * static_cast<double>(input.goods)) /
        static_cast<double>(denom);
    const double a = std::isfinite(rawAccuracy) ? std::clamp(rawAccuracy, 0.0, 1.0) : 0.0;

    out.durationScale = static_cast<float>(d);
    out.accuracyRatio = static_cast<float>(a);
    out.rank = computeRank(out.accuracyRatio, input.obstacleHits);
    out.rankMultiplier = rankMultiplier(out.rank);

    const double modeMult =
        static_cast<double>(getRaceModeConfig(input.mode).creditMultiplier);
    const double dnfMult = input.isDnf ? 0.50 : 1.0;

    const double rawBaseCredits =
        (180.0 + 220.0 * a) * d * modeMult * static_cast<double>(out.rankMultiplier) * dnfMult;
    out.baseCredits = roundNonNegToU32(rawBaseCredits);

    out.freshTrackBonus =
        input.isFreshTrack
            ? roundNonNegToU32(static_cast<double>(out.baseCredits) *
                               static_cast<double>(kFreshTrackBonusRatio))
            : 0u;
    out.firstClearBonus = (input.isFirstClear && !input.isDnf) ? kFirstClearBonusCredits : 0u;

    const uint64_t runCredits64 = static_cast<uint64_t>(out.baseCredits) +
                                  static_cast<uint64_t>(out.freshTrackBonus) +
                                  static_cast<uint64_t>(out.firstClearBonus);
    out.xpEarned = roundNonNegToU32(static_cast<double>(runCredits64) * 0.85);

    uint32_t lvl = std::max<uint32_t>(1u, input.currentLevel);
    const uint64_t earnedXp64 = static_cast<uint64_t>(out.xpEarned);
    uint64_t xpPool =
        (input.currentXpIntoLevel > std::numeric_limits<uint64_t>::max() - earnedXp64)
            ? std::numeric_limits<uint64_t>::max()
            : (input.currentXpIntoLevel + earnedXp64);

    uint32_t gained = 0u;
    while (lvl < std::numeric_limits<uint32_t>::max()) {
        const uint64_t needed = xpRequiredForLevel(lvl);
        if (xpPool < needed) {
            break;
        }
        xpPool -= needed;
        ++lvl;
        ++gained;
    }

    out.newLevel = lvl;
    out.remainingXpIntoLevel = xpPool;
    out.levelsGained = gained;

    const uint64_t levelBonus64 =
        static_cast<uint64_t>(gained) * static_cast<uint64_t>(kLevelUpBonusCredits);
    const uint64_t maxU32 = static_cast<uint64_t>(std::numeric_limits<uint32_t>::max());
    out.levelUpBonus = static_cast<uint32_t>(std::min(levelBonus64, maxU32));
    out.totalCredits = static_cast<uint32_t>(std::min(runCredits64 + levelBonus64, maxU32));

    return out;
}

RewardBreakdown ProgressionSystem::applyRunToProfile(PlayerProfile& profile,
                                                       const std::string& trackHash,
                                                       bool isBuiltInTrack,
                                                       const RunSummaryInput& input,
                                                       uint64_t finalScore,
                                                       uint32_t maxCombo,
                                                       bool* outIsNewBest) const {
    if (profile.level < 1u) {
        profile.level = 1u;
    }

    RunSummaryInput effectiveInput = input;
    effectiveInput.currentLevel = profile.level;
    effectiveInput.currentXpIntoLevel = profile.xp;
    effectiveInput.isFreshTrack = isFreshTrack(profile, trackHash);
    effectiveInput.isFirstClear = isFirstBuiltInClear(profile, trackHash, isBuiltInTrack);

    const RewardBreakdown reward = evaluateRun(effectiveInput);

    const uint64_t addCredits = static_cast<uint64_t>(reward.totalCredits);
    profile.credits =
        (profile.credits > std::numeric_limits<uint64_t>::max() - addCredits)
            ? std::numeric_limits<uint64_t>::max()
            : (profile.credits + addCredits);
    profile.level = reward.newLevel;
    profile.xp = reward.remainingXpIntoLevel;

    SaveManager::pushRecentTrackHash(profile, trackHash);

    bool isNewBest = false;
    if (!input.isDnf && !trackHash.empty()) {
        if (isBuiltInTrack && effectiveInput.isFirstClear) {
            profile.clearedBuiltInTracks.push_back(trackHash);
        }

        auto [it, inserted] = profile.highScores.try_emplace(trackHash);
        TrackHighScore& hs = it->second;
        const uint64_t prevBest = inserted ? 0ULL : hs.bestScore;
        isNewBest = (finalScore > prevBest);
        if (inserted || finalScore > hs.bestScore) {
            hs.bestScore = finalScore;
        }
        if (inserted || static_cast<uint8_t>(reward.rank) >
                            static_cast<uint8_t>(rankFromString(hs.bestRank))) {
            hs.bestRank = rankToString(reward.rank);
        }
        hs.maxCombo = std::max(hs.maxCombo, maxCombo);
        hs.bestAccuracy = std::max(hs.bestAccuracy, reward.accuracyRatio);
    }

    if (outIsNewBest != nullptr) {
        *outIsNewBest = isNewBest;
    }
    return reward;
}

const char* ProgressionSystem::rankToString(RankGrade rank) noexcept {
    switch (rank) {
        case RankGrade::D:     return "D";
        case RankGrade::C:     return "C";
        case RankGrade::B:     return "B";
        case RankGrade::A:     return "A";
        case RankGrade::S:     return "S";
        case RankGrade::SPlus: return "S+";
    }
    return "D";
}

RankGrade ProgressionSystem::rankFromString(std::string_view str) noexcept {
    if (str == "S+") return RankGrade::SPlus;
    if (str == "S")  return RankGrade::S;
    if (str == "A")  return RankGrade::A;
    if (str == "B")  return RankGrade::B;
    if (str == "C")  return RankGrade::C;
    return RankGrade::D;
}

const char* ProgressionSystem::milestoneTitleForLevel(uint32_t level) noexcept {
    if (level >= 30u) return "Overdrive Sovereign";
    if (level >= 21u) return "Synthwave Legend";
    if (level >= 16u) return "Cyber Phantom";
    if (level >= 12u) return "Laser Ace";
    if (level >= 8u)  return "Neon Drifter";
    if (level >= 5u)  return "Outrun Runner";
    if (level >= 3u)  return "Night Cruiser";
    return "Street Rookie";
}

bool ProgressionSystem::isVehicleUnlocked(const PlayerProfile& profile, VehicleId id) noexcept {
    const VehicleSpec& spec = Catalog::vehicle(id);
    return spec.unlockCost == 0u || containsString(profile.unlockedVehicles, spec.stringId);
}

bool ProgressionSystem::isMapUnlocked(const PlayerProfile& profile, MapId id) noexcept {
    const MapSpec& spec = Catalog::map(id);
    return spec.unlockCost == 0u || containsString(profile.unlockedMaps, spec.stringId);
}

bool ProgressionSystem::isPaletteUnlocked(const PlayerProfile& profile, PaletteId id) noexcept {
    const PaletteSpec& spec = Catalog::palette(id);
    return spec.unlockCost == 0u || containsString(profile.unlockedPalettes, spec.stringId);
}

bool ProgressionSystem::unlockVehicle(PlayerProfile& profile, VehicleId id) {
    const VehicleSpec& spec = Catalog::vehicle(id);
    return tryUnlockCatalogItem(profile, profile.unlockedVehicles, spec.stringId, spec.unlockCost);
}

bool ProgressionSystem::unlockMap(PlayerProfile& profile, MapId id) {
    const MapSpec& spec = Catalog::map(id);
    return tryUnlockCatalogItem(profile, profile.unlockedMaps, spec.stringId, spec.unlockCost);
}

bool ProgressionSystem::unlockPalette(PlayerProfile& profile, PaletteId id) {
    const PaletteSpec& spec = Catalog::palette(id);
    return tryUnlockCatalogItem(profile, profile.unlockedPalettes, spec.stringId, spec.unlockCost);
}

bool ProgressionSystem::equipVehicle(PlayerProfile& profile, VehicleId id) {
    const VehicleSpec& spec = Catalog::vehicle(id);
    return tryEquipCatalogItem(
        profile.unlockedVehicles, profile.equipped.vehicleId, spec.stringId, spec.unlockCost);
}

bool ProgressionSystem::equipMap(PlayerProfile& profile, MapId id) {
    const MapSpec& spec = Catalog::map(id);
    return tryEquipCatalogItem(
        profile.unlockedMaps, profile.equipped.mapId, spec.stringId, spec.unlockCost);
}

bool ProgressionSystem::equipPalette(PlayerProfile& profile, PaletteId id) {
    const PaletteSpec& spec = Catalog::palette(id);
    return tryEquipCatalogItem(
        profile.unlockedPalettes, profile.equipped.paletteId, spec.stringId, spec.unlockCost);
}

bool ProgressionSystem::isFreshTrack(const PlayerProfile& profile,
                                     std::string_view trackHash) noexcept {
    if (trackHash.empty()) {
        return false;
    }
    return !containsString(profile.recentTrackHashes, trackHash);
}

bool ProgressionSystem::isFirstBuiltInClear(const PlayerProfile& profile,
                                            std::string_view trackHash,
                                            bool isBuiltInTrack) noexcept {
    if (!isBuiltInTrack || trackHash.empty()) {
        return false;
    }
    return !containsString(profile.clearedBuiltInTracks, trackHash);
}

}  // namespace neon
