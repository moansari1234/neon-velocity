#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "audio/BeatMap.hpp"
#include "gameplay/Catalog.hpp"
#include "gameplay/RaceMode.hpp"
#include "progression/ProgressionSystem.hpp"
#include "progression/SaveManager.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <string>
#include <system_error>

using Catch::Approx;

namespace {

struct TempDirGuard {
    std::filesystem::path root;

    explicit TempDirGuard(const std::string& name) {
        std::error_code ec;
        root = std::filesystem::temp_directory_path(ec) / ("neonvelocity_" + name);
        std::filesystem::remove_all(root, ec);
        std::filesystem::create_directories(root, ec);
    }

    ~TempDirGuard() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

bool writeRawTextFile(const std::filesystem::path& path, const std::string& content) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return false;
        }
    }
    FILE* fp = std::fopen(path.string().c_str(), "wb");
    if (!fp) {
        return false;
    }
    const bool ok = content.empty() ||
                    (std::fwrite(content.data(), 1, content.size(), fp) == content.size());
    std::fflush(fp);
    std::fclose(fp);
    return ok;
}

}  // namespace

TEST_CASE("ProgressionSystem reward sanity across accuracy, modes, and durations",
          "[phase5][progression]") {
    const neon::ProgressionSystem prog;

    constexpr std::array<double, 4> kAccuracies = {0.0, 0.50, 0.95, 1.00};
    constexpr std::array<double, 3> kDurationsSec = {10.0, 180.0, 600.0};
    constexpr std::array<neon::RaceModeId, 4> kModes = {
        neon::RaceModeId::Standard,
        neon::RaceModeId::Zen,
        neon::RaceModeId::Hardcore,
        neon::RaceModeId::Cinematic,
    };

    for (neon::RaceModeId mode : kModes) {
        for (double dur : kDurationsSec) {
            uint32_t prevCredits = 0;
            for (double acc : kAccuracies) {
                neon::RunSummaryInput input;
                input.mode = mode;
                input.totalOrbs = 100;
                input.perfects = static_cast<uint32_t>(std::llround(acc * 100.0));
                input.goods = 0;
                input.obstacleHits = 0;
                input.songPlayedSec = dur;
                input.isDnf = false;
                input.isFirstClear = false;
                input.isFreshTrack = false;
                input.currentLevel = 1;
                input.currentXpIntoLevel = 0;

                const neon::RewardBreakdown r = prog.evaluateRun(input);

                REQUIRE(std::isfinite(r.accuracyRatio));
                REQUIRE(std::isfinite(r.durationScale));
                REQUIRE(std::isfinite(r.rankMultiplier));
                REQUIRE(r.accuracyRatio >= 0.0f);
                REQUIRE(r.accuracyRatio <= 1.0f);
                REQUIRE(r.durationScale >= 0.15f);
                REQUIRE(r.durationScale <= 2.00f);
                REQUIRE(r.rankMultiplier >= 0.75f);
                REQUIRE(r.rankMultiplier <= 1.35f);
                REQUIRE(r.baseCredits > 0u);
                REQUIRE(r.totalCredits >= r.baseCredits);
                REQUIRE(r.xpEarned > 0u);
                REQUIRE(r.newLevel >= 1u);
                REQUIRE(r.totalCredits >= prevCredits);
                prevCredits = r.totalCredits;
            }
        }
    }
}

TEST_CASE("ProgressionSystem anti-exploit 10s clamp, 600s cap, NaN guard, and DNF scaling",
          "[phase5][progression]") {
    const neon::ProgressionSystem prog;

    neon::RunSummaryInput base;
    base.mode = neon::RaceModeId::Standard;
    base.totalOrbs = 100;
    base.perfects = 100;
    base.obstacleHits = 0;

    // 180s baseline: (180 + 220 * 1.0) * 1.0 * 1.0 * 1.35 = 540
    base.songPlayedSec = 180.0;
    const auto r180 = prog.evaluateRun(base);
    REQUIRE(r180.durationScale == Approx(1.0f));
    REQUIRE(r180.rank == neon::RankGrade::SPlus);
    REQUIRE(r180.baseCredits == 540u);
    REQUIRE(r180.xpEarned == static_cast<uint32_t>(std::llround(540.0 * 0.85)));

    // 10s anti-exploit: clamped to D = 0.15 -> 10s <= 0.15/1.0 of 180s
    base.songPlayedSec = 10.0;
    const auto r10 = prog.evaluateRun(base);
    REQUIRE(r10.durationScale == Approx(0.15f));
    REQUIRE(r10.baseCredits == 81u);
    REQUIRE(static_cast<double>(r10.baseCredits) <=
            static_cast<double>(r180.baseCredits) * 0.15 + 0.5);

    // 600s mix: clamped to D = 2.0
    base.songPlayedSec = 600.0;
    const auto r600 = prog.evaluateRun(base);
    REQUIRE(r600.durationScale == Approx(2.0f));
    REQUIRE(r600.baseCredits == 1080u);

    // NaN & negative edge-case guards
    neon::RunSummaryInput bad;
    bad.songPlayedSec = std::numeric_limits<double>::quiet_NaN();
    bad.totalOrbs = 0;
    bad.perfects = 50;  // Clamped safely even if totalOrbs == 0
    bad.goods = 0;
    const auto rBad = prog.evaluateRun(bad);
    REQUIRE(std::isfinite(rBad.accuracyRatio));
    REQUIRE(std::isfinite(rBad.durationScale));
    REQUIRE(std::isfinite(rBad.rankMultiplier));
    REQUIRE(rBad.durationScale == Approx(0.15f));
    REQUIRE(prog.computeRank(std::numeric_limits<float>::quiet_NaN(), 0) == neon::RankGrade::D);

    // DNF 0.50x scaling & suppresses First Clear bonus
    neon::RunSummaryInput dnfInput;
    dnfInput.mode = neon::RaceModeId::Standard;
    dnfInput.totalOrbs = 100;
    dnfInput.perfects = 100;
    dnfInput.obstacleHits = 4;
    dnfInput.songPlayedSec = 180.0;
    dnfInput.isDnf = true;
    dnfInput.isFirstClear = true;
    dnfInput.isFreshTrack = false;
    const auto rDnf = prog.evaluateRun(dnfInput);
    // A = 1.0, hits = 4 -> Rank S (1.20x), D = 1.0, DNF = 0.50 -> 400 * 1.20 * 0.50 = 240
    REQUIRE(rDnf.rank == neon::RankGrade::S);
    REQUIRE(rDnf.baseCredits == 240u);
    REQUIRE(rDnf.firstClearBonus == 0u);
}

TEST_CASE("ProgressionSystem rank thresholds, Fresh Track +15%, First Clear +200, and Level-Up",
          "[phase5][progression]") {
    const neon::ProgressionSystem prog;

    // S+ requires 0 obstacle hits; with >=1 hit at 100% accuracy, drops to S
    REQUIRE(prog.computeRank(1.00f, 0) == neon::RankGrade::SPlus);
    REQUIRE(prog.computeRank(0.98f, 0) == neon::RankGrade::SPlus);
    REQUIRE(prog.computeRank(1.00f, 1) == neon::RankGrade::S);
    REQUIRE(prog.computeRank(0.92f, 0) == neon::RankGrade::S);
    REQUIRE(prog.computeRank(0.82f, 0) == neon::RankGrade::A);
    REQUIRE(prog.computeRank(0.70f, 0) == neon::RankGrade::B);
    REQUIRE(prog.computeRank(0.55f, 0) == neon::RankGrade::C);
    REQUIRE(prog.computeRank(0.549f, 0) == neon::RankGrade::D);

    REQUIRE(std::string(neon::ProgressionSystem::rankToString(neon::RankGrade::SPlus)) == "S+");
    REQUIRE(neon::ProgressionSystem::rankFromString("S+") == neon::RankGrade::SPlus);
    REQUIRE(neon::ProgressionSystem::rankFromString("A") == neon::RankGrade::A);
    REQUIRE(neon::ProgressionSystem::rankFromString("invalid") == neon::RankGrade::D);

    // Monotonic xpRequiredForLevel(L)
    uint64_t prevReq = 0;
    for (uint32_t lvl = 1; lvl <= 50; ++lvl) {
        const uint64_t req = neon::ProgressionSystem::xpRequiredForLevel(lvl);
        REQUIRE(req > prevReq);
        prevReq = req;
        REQUIRE(neon::ProgressionSystem::milestoneTitleForLevel(lvl) != nullptr);
        REQUIRE(std::string(neon::ProgressionSystem::milestoneTitleForLevel(lvl)).size() > 0);
    }
    REQUIRE(neon::ProgressionSystem::xpRequiredForLevel(0) ==
            neon::ProgressionSystem::xpRequiredForLevel(1));

    // Fresh Track +15%, First Clear +200, multi-level-up carry-over XP & +250/level bonus
    // Level 1 req = 450, Level 2 req = round(450 * 2^1.30) = 1108 -> total for 2 levels = 1558
    REQUIRE(neon::ProgressionSystem::xpRequiredForLevel(1) == 450ULL);
    REQUIRE(neon::ProgressionSystem::xpRequiredForLevel(2) == 1108ULL);

    neon::RunSummaryInput multiLvl;
    multiLvl.mode = neon::RaceModeId::Hardcore;  // 1.50x
    multiLvl.totalOrbs = 100;
    multiLvl.perfects = 100;  // A = 1.0, S+ (1.35x)
    multiLvl.obstacleHits = 0;
    multiLvl.songPlayedSec = 360.0;  // D = 2.0
    multiLvl.isDnf = false;
    multiLvl.isFirstClear = true;
    multiLvl.isFreshTrack = true;
    multiLvl.currentLevel = 1;
    multiLvl.currentXpIntoLevel = 200;

    // base = round(400 * 2.0 * 1.50 * 1.35) = 1620
    // fresh = round(1620 * 0.15) = 243
    // firstClear = 200
    // runCredits = 2063, xpEarned = round(2063 * 0.85) = 1754
    // xpPool = 200 + 1754 = 1954 -> -450 (lvl 2, rem 1504) -> -1108 (lvl 3, rem 396)
    // levelsGained = 2, levelUpBonus = 500, totalCredits = 2563
    const auto r = prog.evaluateRun(multiLvl);
    REQUIRE(r.baseCredits == 1620u);
    REQUIRE(r.freshTrackBonus == 243u);
    REQUIRE(r.firstClearBonus == 200u);
    REQUIRE(r.xpEarned == 1754u);
    REQUIRE(r.levelsGained == 2u);
    REQUIRE(r.newLevel == 3u);
    REQUIRE(r.remainingXpIntoLevel == 396ULL);
    REQUIRE(r.levelUpBonus == 500u);
    REQUIRE(r.totalCredits == 2563u);
}

TEST_CASE("ProgressionSystem applyRunToProfile tracks history, first clears, and high scores",
          "[phase5][progression]") {
    const neon::ProgressionSystem prog;
    neon::PlayerProfile profile;

    neon::RunSummaryInput run;
    run.mode = neon::RaceModeId::Standard;
    run.totalOrbs = 100;
    run.perfects = 90;
    run.goods = 10;  // A = 0.96 -> S
    run.obstacleHits = 0;
    run.songPlayedSec = 180.0;

    // 1. DNF on built-in track must NOT mark first clear or high score
    neon::RunSummaryInput dnfRun = run;
    dnfRun.isDnf = true;
    bool isNewBest = true;
    const auto rDnf = prog.applyRunToProfile(profile, "neon_horizon", true, dnfRun, 5000, 15, &isNewBest);
    REQUIRE_FALSE(isNewBest);
    REQUIRE(rDnf.firstClearBonus == 0u);
    REQUIRE(neon::ProgressionSystem::isFirstBuiltInClear(profile, "neon_horizon", true));
    REQUIRE(profile.highScores.find("neon_horizon") == profile.highScores.end());

    // Play 3 other tracks to push "neon_horizon" out of the 3-run recentTrackHashes window
    prog.applyRunToProfile(profile, "cyber_drift", true, run, 8000, 30);
    prog.applyRunToProfile(profile, "chrome_pulse", true, run, 8500, 32);
    prog.applyRunToProfile(profile, "vapor_grid", true, run, 9000, 35);

    // 2. First clean clear on "neon_horizon": gets BOTH Fresh Track (+15%) and First Clear (+200)
    const auto rClear1 = prog.applyRunToProfile(profile, "neon_horizon", true, run, 12000, 42, &isNewBest);
    REQUIRE(isNewBest);
    REQUIRE(rClear1.freshTrackBonus > 0u);
    REQUIRE(rClear1.firstClearBonus == 200u);
    REQUIRE_FALSE(neon::ProgressionSystem::isFirstBuiltInClear(profile, "neon_horizon", true));
    REQUIRE_FALSE(neon::ProgressionSystem::isFreshTrack(profile, "neon_horizon"));
    REQUIRE(profile.highScores.at("neon_horizon").bestScore == 12000ULL);
    REQUIRE(profile.highScores.at("neon_horizon").bestRank == "S");

    // 3. Immediate replay on "neon_horizon": neither Fresh Track nor First Clear; lower score not new best
    const auto rReplay = prog.applyRunToProfile(profile, "neon_horizon", true, run, 9000, 20, &isNewBest);
    REQUIRE_FALSE(isNewBest);
    REQUIRE(rReplay.freshTrackBonus == 0u);
    REQUIRE(rReplay.firstClearBonus == 0u);
    REQUIRE(profile.highScores.at("neon_horizon").bestScore == 12000ULL);

    // 4. Play 3 different tracks -> "neon_horizon" becomes Fresh again, yet still NOT First Clear
    prog.applyRunToProfile(profile, "t1", false, run, 1000, 5);
    prog.applyRunToProfile(profile, "t2", false, run, 1000, 5);
    prog.applyRunToProfile(profile, "t3", false, run, 1000, 5);
    REQUIRE(neon::ProgressionSystem::isFreshTrack(profile, "neon_horizon"));
    REQUIRE_FALSE(neon::ProgressionSystem::isFirstBuiltInClear(profile, "neon_horizon", true));
    const auto rFreshAgain =
        prog.applyRunToProfile(profile, "neon_horizon", true, run, 15000, 55, &isNewBest);
    REQUIRE(isNewBest);
    REQUIRE(rFreshAgain.freshTrackBonus > 0u);
    REQUIRE(rFreshAgain.firstClearBonus == 0u);
    REQUIRE(profile.highScores.at("neon_horizon").bestScore == 15000ULL);
}

TEST_CASE("ProgressionSystem unlock and equip flow validates credits and duplicates",
          "[phase5][progression]") {
    neon::PlayerProfile profile;

    // Starters unlocked by default
    REQUIRE(neon::ProgressionSystem::isVehicleUnlocked(profile, neon::VehicleId::Vector84));
    REQUIRE(neon::ProgressionSystem::isMapUnlocked(profile, neon::MapId::OutrunSunset));
    REQUIRE(neon::ProgressionSystem::isPaletteUnlocked(profile, neon::PaletteId::OutrunClassic));

    // Locked items cannot be equipped and fail unlock without credits
    REQUIRE_FALSE(neon::ProgressionSystem::isVehicleUnlocked(profile, neon::VehicleId::ApexV8));
    REQUIRE_FALSE(neon::ProgressionSystem::equipVehicle(profile, neon::VehicleId::ApexV8));
    REQUIRE(profile.equipped.vehicleId == "vector84");
    REQUIRE_FALSE(neon::ProgressionSystem::unlockVehicle(profile, neon::VehicleId::ApexV8));
    REQUIRE(profile.credits == 0ULL);

    // Grant credits: ApexV8 = 1500, CyberpunkMetropolis = 1200, SolarFlare = 400 -> total 3100
    profile.credits = 3100ULL;
    REQUIRE(neon::ProgressionSystem::unlockVehicle(profile, neon::VehicleId::ApexV8));
    REQUIRE(profile.credits == 1600ULL);
    REQUIRE(neon::ProgressionSystem::isVehicleUnlocked(profile, neon::VehicleId::ApexV8));

    // Duplicate unlock must NOT double-charge or duplicate entry
    REQUIRE(neon::ProgressionSystem::unlockVehicle(profile, neon::VehicleId::ApexV8));
    REQUIRE(profile.credits == 1600ULL);
    REQUIRE(profile.unlockedVehicles.size() == 2u);

    REQUIRE(neon::ProgressionSystem::equipVehicle(profile, neon::VehicleId::ApexV8));
    REQUIRE(profile.equipped.vehicleId == "apex_v8");

    REQUIRE(neon::ProgressionSystem::unlockMap(profile, neon::MapId::CyberpunkMetropolis));
    REQUIRE(profile.credits == 400ULL);
    REQUIRE(neon::ProgressionSystem::equipMap(profile, neon::MapId::CyberpunkMetropolis));
    REQUIRE(profile.equipped.mapId == "cyberpunk_metropolis");

    REQUIRE(neon::ProgressionSystem::unlockPalette(profile, neon::PaletteId::SolarFlare));
    REQUIRE(profile.credits == 0ULL);
    REQUIRE(neon::ProgressionSystem::equipPalette(profile, neon::PaletteId::SolarFlare));
    REQUIRE(profile.equipped.paletteId == "solar_flare");
}

TEST_CASE("SaveManager atomic save/load round-trip, validation, clamping, and BeatMap cache",
          "[phase5][persistence]") {
    TempDirGuard tmp("save_roundtrip");
    const std::string dataDir = (tmp.root / "data").string();
    const std::string cacheDir = (tmp.root / "cache").string();

    neon::SaveManager uninitSave;
    REQUIRE_FALSE(uninitSave.isInitialized());
    REQUIRE_FALSE(uninitSave.init("", cacheDir));

    neon::SaveManager saveMgr;
    REQUIRE(saveMgr.init(dataDir, cacheDir));
    REQUIRE(saveMgr.isInitialized());
    REQUIRE(std::filesystem::path(saveMgr.profilePath()).filename() == "profile.json");

    // Missing profile resets to defaults and returns false
    neon::PlayerProfile loaded;
    loaded.credits = 9999;
    REQUIRE_FALSE(saveMgr.load(loaded));
    REQUIRE(loaded.credits == 0ULL);
    REQUIRE(loaded.level == 1u);
    REQUIRE(loaded.equipped.vehicleId == "vector84");

    // Populate complete profile and save atomically
    neon::PlayerProfile saved;
    saved.credits = 4250;
    saved.xp = 315;
    saved.level = 4;
    saved.unlockedVehicles = {"vector84", "apex_v8"};
    saved.unlockedMaps = {"outrun_sunset", "cyberpunk_metropolis"};
    saved.unlockedPalettes = {"outrun_classic", "solar_flare"};
    saved.equipped.vehicleId = "apex_v8";
    saved.equipped.mapId = "cyberpunk_metropolis";
    saved.equipped.paletteId = "solar_flare";
    saved.equipped.vehicleColors = {0x112233FFu, 0x445566FFu, 0x778899FFu, 0xAABBCCFFu};
    saved.settings.controlScheme = neon::ControlScheme::DirectDrag;
    saved.settings.swipeSensitivity = 1.45f;
    saved.settings.latencyMs = -35;
    saved.settings.masterVol = 0.72f;
    saved.settings.sfxVol = 0.65f;
    saved.settings.graphicsTier = neon::GraphicsTier::Medium;
    saved.settings.showFps = false;
    saved.highScores["neon_horizon"] = {123456ULL, "S+", 88, 0.992f};
    saved.recentTrackHashes = {"neon_horizon", "cyber_drift"};
    saved.clearedBuiltInTracks = {"neon_horizon"};

    for (int i = 0; i < 20; ++i) {
        neon::SaveManager::pushRecentYouTubeUrl(
            saved, "https://youtu.be/track_" + std::to_string(i));
        neon::RecentLocalTrack local;
        local.filePath = "/music/song_" + std::to_string(i) + ".mp3";
        local.displayName = "Song " + std::to_string(i);
        local.idHash = "hash_" + std::to_string(i);
        local.bpm = 120.0f + static_cast<float>(i);
        local.durationSec = 180.0 + static_cast<double>(i);
        neon::SaveManager::pushRecentLocalTrack(saved, local);
    }
    // Duplicate push moves existing entry to front without growing cap
    neon::SaveManager::pushRecentYouTubeUrl(saved, "https://youtu.be/track_10");
    REQUIRE(saved.recentYouTubeUrls.size() == neon::SaveManager::kMaxRecentYouTubeUrls);
    REQUIRE(saved.recentYouTubeUrls.front() == "https://youtu.be/track_10");
    REQUIRE(saved.recentLocalTracks.size() == neon::SaveManager::kMaxRecentLocalTracks);

    REQUIRE(saveMgr.saveAtomic(saved));
    REQUIRE(std::filesystem::exists(saveMgr.profilePath()));
    REQUIRE_FALSE(std::filesystem::exists(saveMgr.profilePath() + ".tmp"));

    neon::PlayerProfile roundTrip;
    REQUIRE(saveMgr.load(roundTrip));
    REQUIRE(roundTrip.schemaVersion == 1u);
    REQUIRE(roundTrip.credits == 4250ULL);
    REQUIRE(roundTrip.xp == 315ULL);
    REQUIRE(roundTrip.level == 4u);
    REQUIRE(roundTrip.equipped.vehicleId == "apex_v8");
    REQUIRE(roundTrip.equipped.mapId == "cyberpunk_metropolis");
    REQUIRE(roundTrip.equipped.paletteId == "solar_flare");
    REQUIRE(roundTrip.equipped.vehicleColors.primaryRgba == 0x112233FFu);
    REQUIRE(roundTrip.equipped.vehicleColors.trailRgba == 0xAABBCCFFu);
    REQUIRE(roundTrip.settings.controlScheme == neon::ControlScheme::DirectDrag);
    REQUIRE(roundTrip.settings.swipeSensitivity == Approx(1.45f));
    REQUIRE(roundTrip.settings.latencyMs == -35);
    REQUIRE(roundTrip.settings.masterVol == Approx(0.72f));
    REQUIRE(roundTrip.settings.sfxVol == Approx(0.65f));
    REQUIRE(roundTrip.settings.graphicsTier == neon::GraphicsTier::Medium);
    REQUIRE_FALSE(roundTrip.settings.showFps);
    REQUIRE(roundTrip.highScores.at("neon_horizon").bestScore == 123456ULL);
    REQUIRE(roundTrip.highScores.at("neon_horizon").bestRank == "S+");
    REQUIRE(roundTrip.recentYouTubeUrls.size() == 15u);
    REQUIRE(roundTrip.recentYouTubeUrls.front() == "https://youtu.be/track_10");
    REQUIRE(roundTrip.recentLocalTracks.size() == 15u);
    REQUIRE(roundTrip.recentTrackHashes.size() == 2u);
    REQUIRE(roundTrip.clearedBuiltInTracks == std::vector<std::string>{"neon_horizon"});

    // Corrupt JSON & schemaVersion mismatch handling
    REQUIRE(writeRawTextFile(saveMgr.profilePath(), "{not valid json!!"));
    neon::PlayerProfile corruptOut;
    corruptOut.credits = 555;
    REQUIRE_FALSE(saveMgr.load(corruptOut));
    REQUIRE(corruptOut.credits == 0ULL);
    REQUIRE(corruptOut.level == 1u);

    REQUIRE(writeRawTextFile(saveMgr.profilePath(), "[1, 2, 3]"));
    REQUIRE_FALSE(saveMgr.load(corruptOut));

    nlohmann::json badSchema = {
        {"schemaVersion", 99},
        {"credits", 99999},
    };
    REQUIRE(writeRawTextFile(saveMgr.profilePath(), badSchema.dump()));
    REQUIRE_FALSE(saveMgr.load(corruptOut));
    REQUIRE(corruptOut.credits == 0ULL);

    // Settings clamping, locked-equipped fallback, starter restoration, and invalid field rejection
    nlohmann::json unclamped = {
        {"schemaVersion", 1},
        {"credits", -100},
        {"level", 0},
        {"unlockedVehicles", nlohmann::json::array()},
        {"unlockedMaps", nlohmann::json::array()},
        {"unlockedPalettes", nlohmann::json::array()},
        {"equipped",
         {
             {"vehicleId", "hyperion_gt"},
             {"mapId", "orbital_space_ring"},
             {"paletteId", "unknown_palette"},
         }},
        {"settings",
         {
             {"swipeSensitivity", 9.0},
             {"latencyMs", -999},
             {"masterVol", 5.0},
             {"sfxVol", -0.5},
         }},
        {"highScores",
         {
             {"bad_track",
              {
                  {"bestScore", -50},
                  {"bestRank", "Z"},
                  {"maxCombo", "oops"},
                  {"bestAccuracy", 1e100},
              }},
         }},
        {"recentTrackHashes", {"h1", "h2", "h3", "h4"}},
    };
    REQUIRE(writeRawTextFile(saveMgr.profilePath(), unclamped.dump()));

    neon::PlayerProfile clamped;
    REQUIRE(saveMgr.load(clamped));
    REQUIRE(clamped.credits == 0ULL);
    REQUIRE(clamped.level == 1u);
    REQUIRE(clamped.settings.swipeSensitivity == Approx(2.0f));
    REQUIRE(clamped.settings.latencyMs == -200);
    REQUIRE(clamped.settings.masterVol == Approx(1.0f));
    REQUIRE(clamped.settings.sfxVol == Approx(0.0f));
    REQUIRE(clamped.highScores.at("bad_track").bestScore == 0ULL);
    REQUIRE(clamped.highScores.at("bad_track").bestRank == "D");
    REQUIRE(clamped.highScores.at("bad_track").maxCombo == 0u);
    REQUIRE(clamped.highScores.at("bad_track").bestAccuracy == Approx(0.0f));
    REQUIRE(clamped.unlockedVehicles == std::vector<std::string>{"vector84"});
    REQUIRE(clamped.unlockedMaps == std::vector<std::string>{"outrun_sunset"});
    REQUIRE(clamped.unlockedPalettes == std::vector<std::string>{"outrun_classic"});
    REQUIRE(clamped.equipped.vehicleId == "vector84");
    REQUIRE(clamped.equipped.mapId == "outrun_sunset");
    REQUIRE(clamped.equipped.paletteId == "outrun_classic");
    REQUIRE(clamped.recentTrackHashes.size() == neon::SaveManager::kMaxRecentTrackHashes);

    // resetProfile overwrites profile.json with fresh defaults
    neon::PlayerProfile fresh;
    fresh.credits = 777;
    REQUIRE(saveMgr.resetProfile(fresh));
    REQUIRE(fresh.credits == 0ULL);
    REQUIRE(fresh.level == 1u);
    REQUIRE(saveMgr.load(fresh));
    REQUIRE(fresh.credits == 0ULL);

    // BeatMap cache round-trip & path traversal protection
    neon::BeatMap bm;
    bm.metadata.idHash = "neon_horizon_standard";
    bm.metadata.title = "Neon Horizon";
    bm.metadata.bpm = 108.0f;
    bm.metadata.durationSec = 135.0;
    bm.metadata.isBuiltIn = true;
    bm.beats.push_back({1.0, 1, neon::BeatStrength::Strong, 0.8f});
    bm.obstacles.push_back({2.0, 0});
    bm.sections.push_back({0.0, 16.0, neon::SectionType::Intro, 0.4f});
    bm.energyCurve = {0.3f, 0.6f, 0.8f};

    REQUIRE(saveMgr.cacheBeatMap(bm));
    REQUIRE(std::filesystem::exists(
        std::filesystem::path(cacheDir) / "beatmaps" / "neon_horizon_standard.json"));

    neon::BeatMap loadedBm;
    REQUIRE(saveMgr.loadCachedBeatMap("neon_horizon_standard", loadedBm));
    REQUIRE(loadedBm.metadata.title == "Neon Horizon");
    REQUIRE(loadedBm.beats.size() == 1u);
    REQUIRE(loadedBm.obstacles.size() == 1u);
    REQUIRE(loadedBm.energyCurve.size() == 3u);

    // Traversal path outside beatmaps/ must never read or write outside cacheDir/beatmaps/
    REQUIRE(writeRawTextFile(std::filesystem::path(cacheDir) / "secret.json",
                             "{\"metadata\":{\"idHash\":\"secret\"}}"));
    neon::BeatMap traversalOut;
    REQUIRE_FALSE(saveMgr.loadCachedBeatMap("../secret", traversalOut));

    neon::BeatMap traversalWrite = bm;
    traversalWrite.metadata.idHash = "../escaped_cache";
    REQUIRE(saveMgr.cacheBeatMap(traversalWrite));
    REQUIRE_FALSE(std::filesystem::exists(
        std::filesystem::path(cacheDir) / "escaped_cache.json"));
    REQUIRE(std::filesystem::exists(
        std::filesystem::path(cacheDir) / "beatmaps" / "___escaped_cache.json"));
}
