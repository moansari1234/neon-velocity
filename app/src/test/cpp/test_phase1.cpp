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
#include "core/InputManager.hpp"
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

TEST_CASE("InputManager Swipe triggers immediately past 36dp within 220ms and isolates UI touches",
          "[phase7][input]") {
    neon::InputManager input;
    input.setViewport(1080, 2400, 2.0f);
    input.setControlScheme(neon::ControlScheme::Swipe);
    input.setSwipeSensitivity(1.0f);

    // thresholdPx = (36 / 1.0) * 2.0 = 72.0 px; strict ">" is required.
    neon::InputActions downActions;
    input.handleTouchDown(0, 500.0f, 1200.0f, 1'000'000'000LL, false, downActions);
    REQUIRE(downActions.tapAnywherePressed);
    REQUIRE(downActions.laneDelta == 0);

    neon::InputActions exactThresholdMove;
    input.handleTouchMove(0, 572.0f, 1200.0f, 1'100'000'000LL, exactThresholdMove);
    REQUIRE(exactThresholdMove.laneDelta == 0);

    // Crossing threshold within 220 ms fires immediately without waiting for finger lift.
    neon::InputActions triggerMove;
    input.handleTouchMove(0, 573.0f, 1200.0f, 1'150'000'000LL, triggerMove);
    REQUIRE(triggerMove.laneDelta == 1);

    // Further motion before lifting finger must not double-trigger.
    neon::InputActions extraMove;
    input.handleTouchMove(0, 300.0f, 1200.0f, 1'180'000'000LL, extraMove);
    REQUIRE(extraMove.laneDelta == 0);
    input.handleTouchUp(0, true);
    REQUIRE_FALSE(input.hasActiveTouch());

    // Drag exceeding 220 ms re-anchors the window instead of dropping subsequent flicks.
    neon::InputActions slowDown;
    input.handleTouchDown(1, 500.0f, 1200.0f, 2'000'000'000LL, false, slowDown);
    neon::InputActions slowMove;
    input.handleTouchMove(1, 600.0f, 1200.0f, 2'230'000'000LL, slowMove);
    REQUIRE(slowMove.laneDelta == 0);

    neon::InputActions reanchoredFlick;
    input.handleTouchMove(1, 520.0f, 1200.0f, 2'310'000'000LL, reanchoredFlick);
    REQUIRE(reanchoredFlick.laneDelta == -1);
    input.handleTouchUp(1, true);

    // Sensitivity 2.0x halves threshold to 36 px.
    input.setSwipeSensitivity(2.0f);
    neon::InputActions sensDown;
    input.handleTouchDown(2, 500.0f, 1200.0f, 3'000'000'000LL, false, sensDown);
    neon::InputActions sensMove;
    input.handleTouchMove(2, 537.0f, 1200.0f, 3'050'000'000LL, sensMove);
    REQUIRE(sensMove.laneDelta == 1);
    input.handleTouchUp(2, true);

    // UI-captured pointer must not trigger gameplay swipes and cancel resets state.
    neon::InputActions uiDown;
    input.handleTouchDown(3, 980.0f, 80.0f, 4'000'000'000LL, true, uiDown);
    REQUIRE_FALSE(uiDown.tapAnywherePressed);
    REQUIRE(input.isTouchCapturedByUi());
    neon::InputActions uiMove;
    input.handleTouchMove(3, 700.0f, 80.0f, 4'050'000'000LL, uiMove);
    REQUIRE(uiMove.laneDelta == 0);
    input.handleTouchCancel();
    REQUIRE_FALSE(input.hasActiveTouch());
    REQUIRE_FALSE(input.isTouchCapturedByUi());
}

TEST_CASE("InputManager Split-Tap and Direct 3-Lane Drag Bar align cleanly",
          "[phase7][input]") {
    neon::InputManager input;
    input.setViewport(1080, 2400, 2.0f);
    input.setControlScheme(neon::ControlScheme::SplitTap);

    // Multi-touch alternating thumbs in Split-Tap without lifting primary finger.
    neon::InputActions leftTap;
    input.handleTouchDown(0, 240.0f, 1500.0f, 100'000'000LL, false, leftTap);
    REQUIRE(leftTap.laneDelta == -1);

    neon::InputActions rightOverlapTap;
    input.handleSecondaryTouchDown(1, 840.0f, 1500.0f, 120'000'000LL, false, rightOverlapTap);
    REQUIRE(rightOverlapTap.laneDelta == 1);

    neon::InputActions uiSecondaryTap;
    input.handleSecondaryTouchDown(2, 1000.0f, 60.0f, 130'000'000LL, true, uiSecondaryTap);
    REQUIRE(uiSecondaryTap.laneDelta == 0);
    input.handleTouchCancel();

    // Direct 3-Lane Drag Bar: bounds match HudScreen bar formula (min(640dp, 0.62*W) centered).
    input.setViewport(2400, 1080, 2.0f);
    input.setControlScheme(neon::ControlScheme::DirectDrag);
    float barX0 = 0.0f;
    float barX1 = 0.0f;
    float dragTopY = 0.0f;
    neon::InputManager::computeDirectDragBarBounds(2400, 1080, 2.0f, barX0, barX1, dragTopY);
    REQUIRE(dragTopY == Catch::Approx(1080.0f * 0.70f));
    REQUIRE(barX0 == Catch::Approx(560.0f));
    REQUIRE(barX1 == Catch::Approx(1840.0f));

    // Above bottom 30% zone does not engage DirectDrag.
    neon::InputActions upperTouch;
    input.handleTouchDown(0, 1200.0f, dragTopY - 20.0f, 200'000'000LL, false, upperTouch);
    REQUIRE(upperTouch.directLane == -1);
    input.handleTouchUp(0, true);

    // Inside bottom 30%: left/center/right thirds map directly to Lanes 0, 1, 2.
    const float barW = barX1 - barX0;
    neon::InputActions dragLeft;
    input.handleTouchDown(0, barX0 + barW * 0.16f, dragTopY + 30.0f, 300'000'000LL, false, dragLeft);
    REQUIRE(dragLeft.directLane == 0);

    // Slightly past div1 inside the 3dp hysteresis band holds Lane 0 cleanly.
    const float div1 = barX0 + barW * (1.0f / 3.0f);
    neon::InputActions dragHystHold;
    input.handleTouchMove(0, div1 + 2.0f, dragTopY + 30.0f, 316'000'000LL, dragHystHold);
    REQUIRE(dragHystHold.directLane == 0);

    neon::InputActions dragCenter;
    input.handleTouchMove(0, barX0 + barW * 0.50f, dragTopY + 32.0f, 332'000'000LL, dragCenter);
    REQUIRE(dragCenter.directLane == 1);

    neon::InputActions dragRightClamp;
    input.handleTouchMove(0, barX1 + 200.0f, dragTopY + 35.0f, 348'000'000LL, dragRightClamp);
    REQUIRE(dragRightClamp.directLane == 2);
    input.handleTouchUp(0, true);
}

TEST_CASE("InputManager Gamepad stick and hat axes use Schmitt deadzone edge triggering",
          "[phase7][input]") {
    neon::InputManager input;

    neon::InputActions deadzone;
    input.handleJoystickAxes(0.40f, 0.0f, deadzone);
    REQUIRE(deadzone.laneDelta == 0);
    REQUIRE(input.prevStickDir() == 0);

    neon::InputActions pushLeft;
    input.handleJoystickAxes(-0.75f, 0.0f, pushLeft);
    REQUIRE(pushLeft.laneDelta == -1);
    REQUIRE(input.prevStickDir() == -1);

    // Holding inside release threshold (-0.40 < -0.30) must not release or re-trigger.
    neon::InputActions holdLeft;
    input.handleJoystickAxes(-0.40f, 0.0f, holdLeft);
    REQUIRE(holdLeft.laneDelta == 0);
    REQUIRE(input.prevStickDir() == -1);

    // Returning inside [-0.30, +0.30] resets edge trigger; hat right (+1.0) fires right.
    neon::InputActions releaseStick;
    input.handleJoystickAxes(-0.20f, 0.0f, releaseStick);
    REQUIRE(releaseStick.laneDelta == 0);
    REQUIRE(input.prevStickDir() == 0);

    neon::InputActions hatRight;
    input.handleJoystickAxes(0.0f, 1.0f, hatRight);
    REQUIRE(hatRight.laneDelta == 1);
    REQUIRE(input.prevStickDir() == 1);

    // Fast cross-over from right (+1) to left (-1) fires immediately without neutral stop.
    neon::InputActions hatFlipLeft;
    input.handleJoystickAxes(0.0f, -1.0f, hatFlipLeft);
    REQUIRE(hatFlipLeft.laneDelta == -1);
    REQUIRE(input.prevStickDir() == -1);

    // Full reset clears joystick edge trigger and any active touch state (pause / focus loss).
    input.reset();
    REQUIRE(input.prevStickDir() == 0);
    REQUIRE_FALSE(input.hasActiveTouch());
}

TEST_CASE("PostProcessPipeline scales blur iterations across GraphicsTier", "[phase7][graphics]") {
    REQUIRE(neon::PostProcessPipeline::blurIterationsForTier(neon::GraphicsTier::Low) == 1);
    REQUIRE(neon::PostProcessPipeline::blurIterationsForTier(neon::GraphicsTier::Medium) == 2);
    REQUIRE(neon::PostProcessPipeline::blurIterationsForTier(neon::GraphicsTier::High) == 3);
}
