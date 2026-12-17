#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "audio/BeatMap.hpp"
#include "gameplay/RaceMode.hpp"
#include "gameplay/RaceSession.hpp"
#include "gameplay/TrackGenerator.hpp"
#include "gameplay/VehicleController.hpp"
#include "render/Camera.hpp"
#include "render/ParticleSystem.hpp"
#include "render/ProceduralMeshBuilder.hpp"

#include <cmath>
#include <vector>

using Catch::Approx;

namespace {

neon::BeatMap makeLinearBeatMap(std::size_t beatCount,
                                double startTimeSec,
                                double intervalSec,
                                int32_t fixedLane = 1,
                                double durationPadSec = 1.0) {
    neon::BeatMap map;
    map.metadata.idHash = "test_phase3";
    map.metadata.title = "Phase 3 Fixture";
    map.metadata.bpm = 120.0f;
    map.metadata.durationSec =
        startTimeSec + static_cast<double>(beatCount) * intervalSec + durationPadSec;
    map.beats.reserve(beatCount);
    for (std::size_t i = 0; i < beatCount; ++i) {
        map.beats.push_back(neon::BeatEvent{
            .timeSec = startTimeSec + static_cast<double>(i) * intervalSec,
            .lane = (fixedLane >= 0) ? fixedLane : static_cast<int32_t>(i % 3u),
            .strength = (i % 4u == 0u) ? neon::BeatStrength::Strong : neon::BeatStrength::Normal,
            .energy = 0.65f,
        });
    }
    return map;
}

}  // namespace

TEST_CASE("RaceSession 2.2s look-ahead spawning and Z alignment", "[phase3][gameplay]") {
    neon::BeatMap map = makeLinearBeatMap(1, 5.0, 0.5, 1, 2.0);
    neon::RaceSession session;
    session.start(map, neon::RaceModeId::Standard);

    // Not spawned before t = 5.0 - 2.2 = 2.8s
    session.step(2.75, 1.0f / 120.0f, 1);
    REQUIRE(session.activeOrbEnd() == 0u);

    // Spawned at exact 2.2s lookahead horizon
    session.step(2.80, 1.0f / 120.0f, 1);
    REQUIRE(session.activeOrbEnd() == 1u);
    REQUIRE(session.orbs()[0].spawned);

    // Check world Z coordinates (negative ahead along -Z, 0 at bumper)
    REQUIRE(neon::RaceSession::computeWorldZ(5.0, 2.8, 48.0f) == Approx(-105.6f));
    REQUIRE(neon::RaceSession::computeWorldZ(5.0, 5.0, 48.0f) == Approx(0.0f));
}

TEST_CASE("RaceSession hit windows (+-55ms PERFECT, +-110ms GOOD) and miss reset",
          "[phase3][gameplay]") {
    neon::BeatMap map;
    map.metadata.durationSec = 10.0;
    map.beats = {
        {1.000, 1, neon::BeatStrength::Normal, 0.5f},  // 1) PERFECT
        {2.000, 2, neon::BeatStrength::Normal, 0.5f},  // 2) Late GOOD (+80ms)
        {3.000, 0, neon::BeatStrength::Normal, 0.5f},  // 3) Early GOOD (-90ms then leave)
        {4.000, 1, neon::BeatStrength::Normal, 0.5f},  // 4) MISS
    };

    neon::RaceSession session;
    session.start(map, neon::RaceModeId::Standard);

    // 1) Stay in lane 1 across 1.000 -> PERFECT (+100 pts)
    session.step(0.910, 1.0f / 120.0f, 1);  // Early GOOD zone -> waits for PERFECT
    REQUIRE(session.state().perfectCount == 0u);
    REQUIRE(session.state().goodCount == 0u);

    session.step(0.965, 1.0f / 120.0f, 1);  // -35ms inside +-55ms -> PERFECT
    REQUIRE(session.state().perfectCount == 1u);
    REQUIRE(session.state().score == 100u);
    REQUIRE(session.state().combo == 1u);

    // 2) Late GOOD on beat at 2.000 (wrong lane until +80ms)
    session.step(2.000, 1.0f / 120.0f, 1);
    session.step(2.045, 1.0f / 120.0f, 1);
    session.step(2.080, 1.0f / 120.0f, 2);  // +80ms -> GOOD (+60 pts)
    REQUIRE(session.state().goodCount == 1u);
    REQUIRE(session.state().score == 160u);
    REQUIRE(session.state().combo == 2u);

    // 3) Early GOOD on beat at 3.000: touch lane 0 at -90ms, move away at -40ms
    session.step(2.910, 1.0f / 120.0f, 0);
    session.step(2.960, 1.0f / 120.0f, 2);
    session.step(3.120, 1.0f / 120.0f, 2);  // Past +110ms -> resolves touchedEarlyGood -> GOOD
    REQUIRE(session.state().goodCount == 2u);
    REQUIRE(session.state().score == 220u);
    REQUIRE(session.state().combo == 3u);

    // 4) Miss beat at 4.000 completely -> resets combo
    session.step(4.125, 1.0f / 120.0f, 0);
    REQUIRE(session.state().missCount == 1u);
    REQUIRE(session.state().combo == 0u);
    REQUIRE(session.state().multiplier == 1u);
    REQUIRE(session.state().score == 220u);
}

TEST_CASE("RaceSession combo tiers (1x-8x), 30-streak Overdrive (+50% & +15% pull), and reset",
          "[phase3][gameplay][overdrive]") {
    neon::BeatMap map = makeLinearBeatMap(55, 1.0, 0.25, 1, 2.0);
    neon::RaceSession session;
    session.start(map, neon::RaceModeId::Standard);

    uint64_t expectedScore = 0;

    // Collect 52 consecutive beats at exact timestamps
    for (std::size_t i = 0; i < 52; ++i) {
        const double t = map.beats[i].timeSec;
        session.step(t, 0.02f, 1);
        const uint32_t streak = static_cast<uint32_t>(i + 1u);
        REQUIRE(session.state().combo == streak);

        if (streak < 10u) {
            REQUIRE(session.state().multiplier == 1u);
            REQUIRE_FALSE(session.state().isOverdrive);
            expectedScore += 100ULL;
        } else if (streak < 25u) {
            REQUIRE(session.state().multiplier == 2u);
            REQUIRE_FALSE(session.state().isOverdrive);
            expectedScore += 200ULL;
        } else if (streak < 30u) {
            REQUIRE(session.state().multiplier == 4u);
            REQUIRE_FALSE(session.state().isOverdrive);
            expectedScore += 400ULL;
        } else if (streak < 50u) {
            REQUIRE(session.state().multiplier == 4u);
            REQUIRE(session.state().isOverdrive);
            expectedScore += 600ULL;  // 100 * 4 * 1.5
        } else {
            REQUIRE(session.state().multiplier == 8u);
            REQUIRE(session.state().isOverdrive);
            expectedScore += 1200ULL;  // 100 * 8 * 1.5 = effective 12x!
        }
        REQUIRE(session.state().score == expectedScore);
    }

    const auto events = session.consumeEvents();
    REQUIRE(events.overdriveActivated);

    // Beat #53 (index 52): verify +15% magnetic pull widens PERFECT from +-55ms to +-63.25ms
    const double t53 = map.beats[52].timeSec;
    session.step(t53 + 0.060, 0.01f, 1);  // +60ms would be GOOD normally, PERFECT in Overdrive!
    REQUIRE(session.state().perfectCount == 53u);

    // Miss beat #54 (index 53) -> resets streak, multiplier, and Overdrive
    const double t54 = map.beats[53].timeSec;
    session.step(t54 + 0.140, 0.01f, 0);
    REQUIRE(session.state().combo == 0u);
    REQUIRE(session.state().multiplier == 1u);
    REQUIRE_FALSE(session.state().isOverdrive);
}

TEST_CASE("RaceSession Standard mode shield (-25%/hit, +2%/orb, 1.0s invuln, 0% DNF)",
          "[phase3][gameplay][modes]") {
    neon::BeatMap map;
    map.metadata.durationSec = 20.0;
    map.beats = {
        {2.5, 1, neon::BeatStrength::Normal, 0.5f},
        {3.5, 1, neon::BeatStrength::Normal, 0.5f},
    };
    map.obstacles = {
        {1.0, 1},  // Hit 1 -> 75%
        {1.4, 1},  // Inside 1.0s invulnerability -> ignored!
        {2.2, 1},  // Outside 1.0s invulnerability -> Hit 2 -> 50%
        // (+2 orbs at 2.5 and 3.5 -> +4% -> 54%)
        {4.5, 1},  // Hit 3 -> 29%
        {6.0, 1},  // Hit 4 -> 4%
        {7.5, 1},  // Hit 5 -> 0% -> DNF!
    };

    neon::RaceSession session;
    session.start(map, neon::RaceModeId::Standard);

    // Hit 1 at 1.0s
    session.step(1.0, 0.016f, 1);
    REQUIRE(session.state().shieldEnergy == Approx(0.75f));
    REQUIRE(session.state().isInvulnerable);
    REQUIRE(session.state().invulnerabilityTimerSec == Approx(1.0f).margin(0.02f));
    auto ev1 = session.consumeEvents();
    REQUIRE(ev1.obstacleCollided);
    REQUIRE_FALSE(ev1.raceFailed);

    // Obstacle at 1.4s is ignored due to 1.0s invulnerability flicker
    session.step(1.4, 0.40f, 1);
    REQUIRE(session.state().shieldEnergy == Approx(0.75f));
    REQUIRE(session.state().hitCount == 1u);

    // Wait past 1.0s invulnerability, hit obstacle at 2.2s -> 50%
    session.step(2.1, 0.70f, 1);
    REQUIRE_FALSE(session.state().isInvulnerable);
    session.step(2.2, 0.10f, 1);
    REQUIRE(session.state().shieldEnergy == Approx(0.50f));
    REQUIRE(session.state().hitCount == 2u);

    // Collect 2 orbs (+2% each -> 54%)
    session.step(2.5, 0.30f, 1);
    session.step(3.5, 1.00f, 1);
    REQUIRE(session.state().shieldEnergy == Approx(0.54f));

    // Remaining hits drain to 0% -> DNF
    session.step(4.5, 1.00f, 1);
    REQUIRE(session.state().shieldEnergy == Approx(0.29f));
    REQUIRE_FALSE(session.state().isFailed);

    session.step(6.0, 1.50f, 1);
    REQUIRE(session.state().shieldEnergy == Approx(0.04f));
    REQUIRE_FALSE(session.state().isFailed);

    session.step(7.5, 1.50f, 1);
    REQUIRE(session.state().shieldEnergy == Approx(0.0f));
    REQUIRE(session.state().isFailed);
    REQUIRE(session.state().isFinished);
    REQUIRE(session.consumeEvents().raceFailed);
}

TEST_CASE("RaceSession Zen, Hardcore, and Cinematic mode shield/fail/autopilot rules",
          "[phase3][gameplay][modes]") {
    // 1) Zen Mode: 0% obstacles even if BeatMap has obstacles, no fail, 0.85x speed
    {
        neon::BeatMap map = makeLinearBeatMap(3, 1.0, 0.5, 1, 2.0);
        map.obstacles = {{1.2, 1}, {1.8, 1}};
        neon::RaceSession zen;
        zen.start(map, neon::RaceModeId::Zen);
        REQUIRE(zen.obstacles().empty());
        zen.step(1.2, 0.1f, 1);
        zen.step(1.8, 0.6f, 1);
        REQUIRE(zen.state().hitCount == 0u);
        REQUIRE_FALSE(zen.state().isFailed);
        REQUIRE(zen.modeConfig().speedMultiplier == Approx(0.85f));
    }

    // 2) Hardcore Mode: -15% narrow window, 1-Hit Shield, 40 clean beats recharge, 2nd hit fails
    {
        neon::BeatMap map = makeLinearBeatMap(45, 2.0, 0.25, 1, 2.0);
        map.obstacles = {
            {1.0, 1},   // Breaks 1-Hit Shield (survives!)
            {14.0, 1},  // After 40 clean beats -> shield recharged, survives again!
            {15.5, 1},  // Hit while shield broken -> DNF!
        };

        neon::RaceSession hc;
        hc.start(map, neon::RaceModeId::Hardcore);
        REQUIRE(hc.modeConfig().speedMultiplier == Approx(1.25f));

        // 1st hit breaks shield (1.0 -> 0.0), does NOT fail
        hc.step(1.0, 0.1f, 1);
        REQUIRE(hc.state().shieldEnergy == Approx(0.0f));
        REQUIRE_FALSE(hc.state().isFailed);

        // Step past invulnerability
        hc.step(1.9, 0.9f, 1);

        // Verify narrow -15% window: beat #0 at 2.0s; +50ms is > 55ms * 0.85 = 46.75ms -> GOOD
        hc.step(2.050, 0.15f, 1);
        REQUIRE(hc.state().goodCount == 1u);
        REQUIRE(hc.state().perfectCount == 0u);
        REQUIRE(hc.state().hardcoreCleanBeats == 1u);

        // Collect 39 more clean beats (indices 1..39) -> total 40 clean beats -> shield recharges!
        for (std::size_t i = 1; i < 40; ++i) {
            hc.step(map.beats[i].timeSec, 0.25f, 1);
        }
        REQUIRE(hc.state().shieldEnergy == Approx(1.0f));
        REQUIRE(hc.state().hardcoreCleanBeats == 0u);
        REQUIRE(hc.consumeEvents().shieldRecharged);

        // Hit at 14.0s breaks recharged shield again without failing
        hc.step(14.0, 1.2f, 1);
        REQUIRE(hc.state().shieldEnergy == Approx(0.0f));
        REQUIRE_FALSE(hc.state().isFailed);

        // Hit at 15.5s while shield broken -> DNF!
        hc.step(15.5, 1.5f, 1);
        REQUIRE(hc.state().isFailed);
        REQUIRE(hc.state().isFinished);
    }

    // 3) Cinematic Mode: AI auto-collects rotating lanes (0, 1, 2) with PERFECT timing
    {
        neon::BeatMap map = makeLinearBeatMap(12, 1.0, 0.4, -1, 1.0);
        map.obstacles = {{1.5, 1}};
        neon::RaceSession cin;
        cin.start(map, neon::RaceModeId::Cinematic);
        REQUIRE(cin.obstacles().empty());
        REQUIRE(cin.modeConfig().isAutopilot);

        // Player passes wrong lane (0) every step; autopilot still steers & hits every beat!
        for (double t = 0.0; t <= map.metadata.durationSec + 0.1; t += 0.02) {
            cin.step(t, 0.02f, 0);
        }
        REQUIRE(cin.state().perfectCount == 12u);
        REQUIRE(cin.state().missCount == 0u);
        REQUIRE(cin.state().isFinished);
        REQUIRE_FALSE(cin.state().isFailed);
    }
}

TEST_CASE("TrackGenerator curve bounds, drop elevation, Camera FOV & Cinematic modes, and ParticleSystem",
          "[phase3][track][camera][render]") {
    // TrackGenerator phrase curves & elevation
    neon::TrackGenerator track;
    track.reset();
    track.setBpm(128.0f);

    for (int i = 0; i < 240; ++i) {
        track.update(static_cast<double>(i) * 0.05, 0.05f, 0.85f, neon::SectionType::Build);
    }
    const float buildY = track.curveState().curveY;
    REQUIRE(buildY > 0.20f);
    REQUIRE(track.curveState().curveX >= -1.0f);
    REQUIRE(track.curveState().curveX <= 1.0f);

    for (int i = 0; i < 180; ++i) {
        track.update(12.0 + static_cast<double>(i) * 0.05, 0.05f, 0.95f, neon::SectionType::Drop);
    }
    const float dropY = track.curveState().curveY;
    REQUIRE(dropY < 0.0f);
    REQUIRE(dropY >= -0.60f);

    const glm::vec3 bent = neon::TrackGenerator::evaluateTrackCurve(
        glm::vec3(0.0f, 0.0f, -100.0f), track.curveState());
    REQUIRE(std::isfinite(bent.x));
    REQUIRE(std::isfinite(bent.y));

    // Camera dynamic FOV [62, 84], 220ms shake, and Cinematic cycling
    REQUIRE(neon::Camera::computeTargetFov(0.0f, 0.0f, 1.0f) == Approx(62.0f));
    REQUIRE(neon::Camera::computeTargetFov(1.0f, 1.0f, 1.25f) == Approx(84.0f));

    neon::Camera cam;
    cam.reset();
    cam.setCinematicMode(true);
    cam.triggerShake(0.40f, 0.22f);
    for (int i = 0; i < 900; ++i) {
        cam.step(1.0f / 60.0f, 1.5f, 8.0f, 76.0f);
    }
    glm::vec3 camPos, right, up;
    const glm::mat4 vp = cam.computeViewProj(16.0f / 9.0f, 0.5f, camPos);
    cam.computeBasisVectors(0.5f, right, up);
    REQUIRE(std::isfinite(vp[0][0]));
    REQUIRE(glm::length(right) == Approx(1.0f).margin(0.01f));
    REQUIRE(glm::length(up) == Approx(1.0f).margin(0.01f));

    // Procedural Beat Orb (20..40 tris) and Obstacle Barrier (width=2.6, height=1.6)
    const neon::MeshData orb = neon::ProceduralMeshBuilder::buildBeatOrb();
    REQUIRE(orb.triangleCount() >= 20u);
    REQUIRE(orb.triangleCount() <= 40u);

    const neon::MeshData barrier = neon::ProceduralMeshBuilder::buildObstacleBarrier();
    REQUIRE_FALSE(barrier.empty());
    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    for (const auto& v : barrier.vertices) {
        minX = std::min(minX, v.pos.x);
        maxX = std::max(maxX, v.pos.x);
        minY = std::min(minY, v.pos.y);
        maxY = std::max(maxY, v.pos.y);
    }
    REQUIRE(maxX - minX >= 2.55f);
    REQUIRE(maxY - minY == Approx(1.60f).margin(0.05f));

    // ParticleSystem 512-slot fixed pool cap & zero-leak decay
    neon::ParticleSystem particles;
    REQUIRE(particles.init());
    particles.emitSparks(glm::vec3(0.0f, 0.5f, 0.0f), 36u, glm::vec4(1.0f, 0.2f, 0.1f, 1.0f));
    particles.step(0.016f, 48.0f);
    REQUIRE(particles.activeCount() == 36u);

    // Overflowing past 512 overwrites oldest slots cleanly without exceeding kMaxParticles
    particles.emitBurst(neon::ParticleEmitParams{}, 600u);
    particles.step(0.016f, 48.0f);
    REQUIRE(particles.activeCount() <= neon::ParticleSystem::kMaxParticles);

    for (int i = 0; i < 120; ++i) {
        particles.step(0.05f, 48.0f);
    }
    REQUIRE(particles.activeCount() == 0u);
}

TEST_CASE("RaceSession live streaming mode spawns, hits, compacts, and completes cleanly",
          "[phase6][gameplay][live]") {
    neon::RaceSession session;
    session.startLive(neon::RaceModeId::Standard, 0.0);
    REQUIRE(session.isLiveMode());

    const neon::BeatEvent batch1[2] = {
        {1.00, 1, neon::BeatStrength::Strong, 0.7f},
        {2.00, 2, neon::BeatStrength::Normal, 0.6f},
    };
    const neon::ObstacleEvent obs1[1] = {
        {1.50, 0},
    };
    session.appendLiveEvents(batch1, 2, obs1, 1);

    // Collect first orb at 1.00 in lane 1 -> PERFECT
    session.step(1.00, 1.0f / 120.0f, 1);
    REQUIRE(session.state().perfectCount == 1u);
    REQUIRE_FALSE(session.state().isFinished);

    // Pass obstacle cleanly in lane 2
    session.step(1.50, 1.0f / 120.0f, 2);
    REQUIRE(session.state().hitCount == 0u);

    // Collect second orb at 2.00 in lane 2 -> PERFECT
    session.step(2.00, 1.0f / 120.0f, 2);
    REQUIRE(session.state().perfectCount == 2u);
    REQUIRE_FALSE(session.state().isFinished);  // Wait until live track end is signaled

    session.markLiveTrackEnded();
    session.step(2.35, 1.0f / 120.0f, 2);
    REQUIRE(session.state().isFinished);
}

TEST_CASE("ParticleSystem enforces GraphicsTier caps and emission scaling without allocations",
          "[phase7][particles][graphics]") {
    REQUIRE(neon::ParticleSystem::maxParticlesForTier(neon::GraphicsTier::Low) == 256u);
    REQUIRE(neon::ParticleSystem::maxParticlesForTier(neon::GraphicsTier::Medium) == 384u);
    REQUIRE(neon::ParticleSystem::maxParticlesForTier(neon::GraphicsTier::High) == 512u);

    neon::ParticleSystem particles;
    particles.setGraphicsTier(neon::GraphicsTier::Low);
    REQUIRE(particles.init());
    REQUIRE(particles.graphicsTier() == neon::GraphicsTier::Low);
    REQUIRE(particles.activeCap() == 256u);

    // 50% emission scaling on Low (36 -> 18) and strict 256-slot cap enforcement.
    particles.emitSparks(glm::vec3(0.0f), 36u, glm::vec4(1.0f));
    particles.step(0.001f);
    REQUIRE(particles.activeCount() == 18u);

    particles.clear();
    particles.emitSparks(glm::vec3(0.0f), 600u, glm::vec4(1.0f));
    particles.step(0.001f);
    REQUIRE(particles.activeCount() == 256u);

    // 75% emission scaling on Medium (36 -> 27) and 384-slot cap enforcement.
    particles.clear();
    particles.setGraphicsTier(neon::GraphicsTier::Medium);
    REQUIRE(particles.activeCap() == 384u);
    particles.emitSparks(glm::vec3(0.0f), 36u, glm::vec4(1.0f));
    particles.step(0.001f);
    REQUIRE(particles.activeCount() == 27u);

    particles.clear();
    particles.emitSparks(glm::vec3(0.0f), 600u, glm::vec4(1.0f));
    particles.step(0.001f);
    REQUIRE(particles.activeCount() == 384u);

    // High tier allows full 512 particles; downscaling immediately clamps live count.
    particles.clear();
    particles.setGraphicsTier(neon::GraphicsTier::High);
    REQUIRE(particles.activeCap() == 512u);
    particles.emitSparks(glm::vec3(0.0f), 512u, glm::vec4(1.0f));
    particles.step(0.001f);
    REQUIRE(particles.activeCount() == 512u);

    particles.setGraphicsTier(neon::GraphicsTier::Low);
    REQUIRE(particles.activeCount() <= 256u);
}
