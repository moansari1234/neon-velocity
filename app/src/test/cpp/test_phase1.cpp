#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "audio/AudioDecoder.hpp"
#include "audio/AudioEngine.hpp"
#include "audio/BeatMap.hpp"
#include "audio/FFTProcessor.hpp"
#include "audio/LiveBeatPredictor.hpp"
#include "audio/OfflineBeatAnalyzer.hpp"
#include "audio/SynthTrackGenerator.hpp"
#include "core/GameState.hpp"
#include "core/SpscRingBuffer.hpp"
#include "core/Time.hpp"
#include "gameplay/Catalog.hpp"
#include "gameplay/RaceMode.hpp"
#include "gameplay/RaceSession.hpp"
#include "gameplay/TrackGenerator.hpp"
#include "gameplay/VehicleController.hpp"
#include "progression/ProgressionSystem.hpp"
#include "progression/SaveManager.hpp"
#include "render/Camera.hpp"
#include "render/ParticleSystem.hpp"
#include "render/PostProcess.hpp"
#include "render/ProceduralMeshBuilder.hpp"
#include "ui/screens/GarageScreen.hpp"
#include "ui/screens/HudScreen.hpp"
#include "ui/screens/IScreen.hpp"
#include "ui/screens/MainMenuScreen.hpp"
#include "ui/screens/MapModeScreen.hpp"
#include "ui/screens/MusicHubScreen.hpp"
#include "ui/screens/PauseScreen.hpp"
#include "ui/screens/ResultsScreen.hpp"
#include "ui/screens/SettingsScreen.hpp"
#include "ui/screens/TitleScreen.hpp"

#include <cmath>
#include <vector>

using Catch::Approx;

TEST_CASE("VehicleController 3-lane spring physics and clamping", "[phase1][gameplay]") {
    neon::VehicleController car;
    car.reset(1);

    REQUIRE(car.targetLane() == 1);
    REQUIRE(car.positionX() == Approx(0.0f));

    // Clamping at boundaries
    REQUIRE_FALSE(car.setTargetLane(1));
    REQUIRE(car.shiftLane(-1));
    REQUIRE(car.targetLane() == 0);
    REQUIRE_FALSE(car.shiftLane(-1));  // Cannot go past lane 0

    REQUIRE(car.shiftLane(1));
    REQUIRE(car.shiftLane(1));
    REQUIRE(car.targetLane() == 2);
    REQUIRE_FALSE(car.shiftLane(1));   // Cannot go past lane 2

    // Simulate lane transition from 1 -> 2 at 120 Hz fixed step
    car.reset(1);
    REQUIRE(car.shiftLane(1));
    constexpr float kFixedDt = 1.0f / 120.0f;
    float maxObservedX = 0.0f;
    float maxAbsRoll = 0.0f;

    // 16 steps ~= 133 ms: car has decisively crossed the lane divider (x > 1.6f)
    for (int i = 0; i < 16; ++i) {
        car.step(kFixedDt, 1.0f, 0.0f, 0.0f);
        REQUIRE(std::isfinite(car.positionX()));
        REQUIRE(std::isfinite(car.rollDeg()));
        maxObservedX = std::max(maxObservedX, car.positionX());
        maxAbsRoll = std::max(maxAbsRoll, std::fabs(car.rollDeg()));
    }

    REQUIRE(car.positionX() > 2.20f);
    REQUIRE(maxObservedX <= 3.25f);
    REQUIRE(maxAbsRoll <= neon::VehicleController::kDefaultMaxBankDeg + 0.01f);

    // After 0.5s total (44 more steps = 60 steps), fully settled at +3.2f
    for (int i = 0; i < 44; ++i) {
        car.step(kFixedDt, 1.0f, 0.0f, 0.0f);
        maxObservedX = std::max(maxObservedX, car.positionX());
    }
    REQUIRE(maxObservedX <= 3.25f);
    REQUIRE(car.positionX() == Approx(3.2f).margin(0.01f));
    REQUIRE(car.rollDeg() == Approx(0.0f).margin(0.05f));
    REQUIRE(car.distanceTraveled() > 20.0f);
    REQUIRE(car.wheelSpinRad() >= 0.0f);
}

TEST_CASE("VehicleController effective speed and hoverbike banking", "[phase1][gameplay]") {
    // Base speed = 48.0 * mode * (1 + 0.45*E + 0.15*overdrive)
    REQUIRE(neon::VehicleController::computeEffectiveSpeed(1.0f, 0.0f, 0.0f) == Approx(48.0f));
    REQUIRE(neon::VehicleController::computeEffectiveSpeed(1.25f, 1.0f, 1.0f) ==
            Approx(48.0f * 1.25f * 1.60f));

    neon::VehicleController bike;
    bike.reset(0);
    bike.setHoverbikeMode(true);
    bike.setTargetLane(2);
    float maxAbsRoll = 0.0f;
    for (int i = 0; i < 30; ++i) {
        bike.step(1.0f / 120.0f, 1.0f, 0.5f, 1.0f);
        maxAbsRoll = std::max(maxAbsRoll, std::fabs(bike.rollDeg()));
    }
    REQUIRE(maxAbsRoll > 18.0f);
    REQUIRE(maxAbsRoll <= 28.01f);
    REQUIRE(bike.pitchDeg() > 0.0f);
}

TEST_CASE("SpscRingBuffer push/pop and wrap-around FIFO integrity", "[phase1][core]") {
    neon::SpscRingBuffer<int, 8> ring;
    REQUIRE(ring.availableRead() == 0);
    REQUIRE(ring.availableWrite() == 8);

    for (int i = 1; i <= 8; ++i) {
        REQUIRE(ring.push(i));
    }
    REQUIRE_FALSE(ring.push(99));  // Full
    REQUIRE(ring.availableRead() == 8);
    REQUIRE(ring.availableWrite() == 0);

    int val = 0;
    for (int i = 1; i <= 5; ++i) {
        REQUIRE(ring.pop(val));
        REQUIRE(val == i);
    }

    // Batch wrap-around push/pop
    const int batchIn[4] = {100, 101, 102, 103};
    REQUIRE(ring.pushBatch(batchIn, 4) == 4);
    REQUIRE(ring.availableRead() == 7);

    int batchOut[7]{};
    REQUIRE(ring.popBatch(batchOut, 7) == 7);
    REQUIRE(batchOut[0] == 6);
    REQUIRE(batchOut[1] == 7);
    REQUIRE(batchOut[2] == 8);
    REQUIRE(batchOut[3] == 100);
    REQUIRE(batchOut[4] == 101);
    REQUIRE(batchOut[5] == 102);
    REQUIRE(batchOut[6] == 103);
    REQUIRE_FALSE(ring.pop(val));
}

TEST_CASE("RaceMode configurations and Clock calibration", "[phase1][core]") {
    const auto stdCfg = neon::getRaceModeConfig(neon::RaceModeId::Standard);
    const auto zenCfg = neon::getRaceModeConfig(neon::RaceModeId::Zen);
    const auto hcCfg = neon::getRaceModeConfig(neon::RaceModeId::Hardcore);
    const auto cinCfg = neon::getRaceModeConfig(neon::RaceModeId::Cinematic);

    REQUIRE(stdCfg.speedMultiplier == Approx(1.00f));
    REQUIRE(stdCfg.hitShieldPenalty == Approx(0.25f));
    REQUIRE(zenCfg.obstacleDensity == Approx(0.0f));
    REQUIRE_FALSE(zenCfg.hasFailRule);
    REQUIRE(hcCfg.speedMultiplier == Approx(1.25f));
    REQUIRE(hcCfg.hardcoreRechargeBeats == 40);
    REQUIRE(cinCfg.isAutopilot);
    REQUIRE(cinCfg.isMinimalHud);

    neon::Clock clock;
    clock.setAudioCalibrationOffsetSec(0.50);  // Clamped to 0.25s
    REQUIRE(clock.audioCalibrationOffsetSec() == Approx(0.25));
    REQUIRE(clock.syncedAudioTime(1.0) == Approx(1.25));
}

TEST_CASE("ProceduralMeshBuilder generates valid Road Ribbon and Vector-84", "[phase1][render]") {
    const neon::MeshData road = neon::ProceduralMeshBuilder::buildRoadRibbon();
    REQUIRE_FALSE(road.empty());
    REQUIRE(road.triangleCount() == neon::ProceduralMeshBuilder::kRoadSegments * 8 * 2);

    float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
    bool hasEmissiveRail = false;
    bool hasNonEmissiveAsphalt = false;
    for (const auto& v : road.vertices) {
        REQUIRE(std::isfinite(v.pos.x));
        REQUIRE(std::isfinite(v.pos.y));
        REQUIRE(std::isfinite(v.pos.z));
        REQUIRE(std::isfinite(v.normal.x));
        minX = std::min(minX, v.pos.x);
        maxX = std::max(maxX, v.pos.x);
        minZ = std::min(minZ, v.pos.z);
        maxZ = std::max(maxZ, v.pos.z);
        if (v.emissiveMask > 0.5f) {
            hasEmissiveRail = true;
        } else {
            hasNonEmissiveAsphalt = true;
        }
    }
    REQUIRE(minX == Approx(-5.4f));
    REQUIRE(maxX == Approx(5.4f));
    REQUIRE(minZ == Approx(-220.0f));
    REQUIRE(maxZ == Approx(12.0f));
    REQUIRE(hasEmissiveRail);
    REQUIRE(hasNonEmissiveAsphalt);

    const neon::VehicleMeshes v84 = neon::ProceduralMeshBuilder::buildVector84();
    REQUIRE_FALSE(v84.chassis.empty());
    REQUIRE_FALSE(v84.wheel.empty());

    const uint32_t totalTris = v84.chassis.triangleCount() + 4 * v84.wheel.triangleCount();
    REQUIRE(totalTris >= 250);
    REQUIRE(totalTris <= 900);

    bool hasEmissiveTrim = false;
    for (const auto& v : v84.chassis.vertices) {
        REQUIRE(std::isfinite(v.pos.x));
        if (v.emissiveMask >= 0.9f) {
            hasEmissiveTrim = true;
        }
    }
    REQUIRE(hasEmissiveTrim);
    REQUIRE(v84.wheelOffsets[0].x < 0.0f);
    REQUIRE(v84.wheelOffsets[1].x > 0.0f);
    REQUIRE(v84.wheelOffsets[2].z > 0.0f);
}

TEST_CASE("Camera interpolation produces finite ViewProj matrix", "[phase1][render]") {
    neon::Camera cam;
    cam.reset();
    for (int i = 0; i < 20; ++i) {
        cam.step(1.0f / 120.0f, 3.2f, -12.0f, 68.0f);
    }
    glm::vec3 camPos(0.0f);
    const glm::mat4 vp = cam.computeViewProj(16.0f / 9.0f, 0.5f, camPos);
    REQUIRE(std::isfinite(camPos.x));
    REQUIRE(std::isfinite(vp[0][0]));
    REQUIRE(std::isfinite(vp[3][3]));
}

TEST_CASE("Stub interfaces and JSON contract compile cleanly", "[phase1][stubs]") {
    REQUIRE(neon::FFTConstants::kWindowSize == 1024);
    REQUIRE(neon::FFTConstants::kHopSize == 512);
    REQUIRE(neon::FFTConstants::kNumBands == 32);
    REQUIRE(neon::SynthTrackGenerator::kTrackCount == 5);
    REQUIRE(neon::Catalog::kVehicleCount == 4);
    REQUIRE(neon::Catalog::kMapCount == 5);
    REQUIRE(neon::Catalog::kPaletteCount == 6);
    REQUIRE(neon::ParticleSystem::kMaxParticles == 512);
    REQUIRE(neon::SaveManager::kMaxRecentYouTubeUrls == 15);

    neon::PlayerProfile profile;
    nlohmann::json j = {
        {"schemaVersion", profile.schemaVersion},
        {"credits", profile.credits},
        {"level", profile.level},
        {"vehicle", profile.equipped.vehicleId}
    };
    REQUIRE(j["schemaVersion"] == 1);
    REQUIRE(j["vehicle"] == "vector84");
}
