#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/glm.hpp>

#include "gameplay/Catalog.hpp"
#include "render/ProceduralMeshBuilder.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

using Catch::Approx;

namespace {

void checkMeshInvariants(const neon::MeshData& mesh, const char* label) {
    INFO("Checking mesh invariants for: " << label);
    REQUIRE_FALSE(mesh.empty());
    REQUIRE_FALSE(mesh.vertices.empty());
    REQUIRE_FALSE(mesh.indices.empty());
    REQUIRE(mesh.indices.size() % 3u == 0u);
    REQUIRE(mesh.triangleCount() > 0u);

    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const neon::Vertex& v = mesh.vertices[i];
        INFO("Vertex index: " << i);
        REQUIRE(std::isfinite(v.pos.x));
        REQUIRE(std::isfinite(v.pos.y));
        REQUIRE(std::isfinite(v.pos.z));
        REQUIRE(std::isfinite(v.normal.x));
        REQUIRE(std::isfinite(v.normal.y));
        REQUIRE(std::isfinite(v.normal.z));
        REQUIRE(std::isfinite(v.uv.x));
        REQUIRE(std::isfinite(v.uv.y));
        REQUIRE(std::isfinite(v.emissiveMask));

        const float normalLen = glm::length(v.normal);
        REQUIRE(std::isfinite(normalLen));
        REQUIRE(std::fabs(normalLen - 1.0f) < 1e-2f);
    }

    for (std::size_t t = 0; t + 2u < mesh.indices.size(); t += 3u) {
        const uint32_t i0 = mesh.indices[t + 0u];
        const uint32_t i1 = mesh.indices[t + 1u];
        const uint32_t i2 = mesh.indices[t + 2u];
        INFO("Triangle index: " << (t / 3u));
        REQUIRE(i0 < mesh.vertices.size());
        REQUIRE(i1 < mesh.vertices.size());
        REQUIRE(i2 < mesh.vertices.size());
        REQUIRE(i0 != i1);
        REQUIRE(i1 != i2);
        REQUIRE(i0 != i2);

        const glm::vec3& p0 = mesh.vertices[i0].pos;
        const glm::vec3& p1 = mesh.vertices[i1].pos;
        const glm::vec3& p2 = mesh.vertices[i2].pos;
        const float twiceArea = glm::length(glm::cross(p1 - p0, p2 - p0));
        REQUIRE(std::isfinite(twiceArea));
        REQUIRE(twiceArea > 1e-6f);
    }
}

void checkPlacements(const std::vector<neon::MapPropPlacement>& placements,
                     float corridorSpanZ,
                     const char* label) {
    INFO("Checking placements for: " << label);
    REQUIRE_FALSE(placements.empty());
    for (std::size_t i = 0; i < placements.size(); ++i) {
        const neon::MapPropPlacement& p = placements[i];
        INFO("Placement index: " << i);
        for (int c = 0; c < 4; ++c) {
            REQUIRE(std::isfinite(p.posScale[c]));
            REQUIRE(std::isfinite(p.color[c]));
            REQUIRE(std::isfinite(p.extra[c]));
        }
        REQUIRE(p.posScale.w > 0.0f);
        REQUIRE(p.posScale.z >= 0.0f);
        REQUIRE(p.posScale.z < corridorSpanZ);
        REQUIRE(p.extra.y >= 0.0f);
        REQUIRE(p.extra.y <= 31.0f);
        REQUIRE(p.color.a > 0.0f);
    }
}

bool hasEmissiveVertices(const neon::MeshData& mesh, float threshold = 0.9f) {
    for (const auto& v : mesh.vertices) {
        if (v.emissiveMask >= threshold) {
            return true;
        }
    }
    return false;
}

uint32_t totalVehicleTriangles(const neon::VehicleMeshes& vm) {
    return vm.chassis.triangleCount() +
           vm.wheelCount * vm.wheel.triangleCount() +
           vm.activeWing.triangleCount();
}

glm::vec4 hexRgba(uint8_t r, uint8_t g, uint8_t b) {
    return glm::vec4(static_cast<float>(r) / 255.0f,
                     static_cast<float>(g) / 255.0f,
                     static_cast<float>(b) / 255.0f,
                     1.0f);
}

}  // namespace

TEST_CASE("ProceduralMeshBuilder builds all 4 distinct valid vehicles", "[phase4][render][vehicles]") {
    const neon::VehicleMeshes v84 = neon::ProceduralMeshBuilder::buildVector84();
    const neon::VehicleMeshes apex = neon::ProceduralMeshBuilder::buildApexV8();
    const neon::VehicleMeshes pulse = neon::ProceduralMeshBuilder::buildPulseX();
    const neon::VehicleMeshes hyper = neon::ProceduralMeshBuilder::buildHyperionGT();

    // Check dispatch consistency via buildVehicle(VehicleId)
    REQUIRE(neon::ProceduralMeshBuilder::buildVehicle(neon::VehicleId::Vector84).chassis.triangleCount() ==
            v84.chassis.triangleCount());
    REQUIRE(neon::ProceduralMeshBuilder::buildVehicle(neon::VehicleId::ApexV8).chassis.triangleCount() ==
            apex.chassis.triangleCount());
    REQUIRE(neon::ProceduralMeshBuilder::buildVehicle(neon::VehicleId::PulseX).chassis.triangleCount() ==
            pulse.chassis.triangleCount());
    REQUIRE(neon::ProceduralMeshBuilder::buildVehicle(neon::VehicleId::HyperionGT).chassis.triangleCount() ==
            hyper.chassis.triangleCount());

    const std::array<std::pair<const char*, const neon::VehicleMeshes*>, 4> roster = {{
        {"Vector-84", &v84},
        {"Apex V8", &apex},
        {"Pulse-X", &pulse},
        {"Hyperion GT", &hyper},
    }};

    std::set<std::tuple<uint32_t, std::size_t, uint32_t>> uniqueSignatures;

    for (const auto& [name, vmPtr] : roster) {
        const neon::VehicleMeshes& vm = *vmPtr;
        INFO("Vehicle: " << name);
        checkMeshInvariants(vm.chassis, name);
        checkMeshInvariants(vm.wheel, name);
        REQUIRE(hasEmissiveVertices(vm.chassis, 0.9f));

        for (uint32_t w = 0; w < vm.wheelCount; ++w) {
            REQUIRE(std::isfinite(vm.wheelOffsets[w].x));
            REQUIRE(std::isfinite(vm.wheelOffsets[w].y));
            REQUIRE(std::isfinite(vm.wheelOffsets[w].z));
        }

        const uint32_t totalTris = totalVehicleTriangles(vm);
        REQUIRE(totalTris >= 250u);
        REQUIRE(totalTris <= 900u);

        uniqueSignatures.emplace(vm.chassis.triangleCount(),
                                 vm.chassis.vertices.size(),
                                 vm.wheel.triangleCount());
    }

    // All 4 vehicles must have distinct geometry signatures
    REQUIRE(uniqueSignatures.size() == 4u);

    // Vehicle-specific structural contracts
    REQUIRE_FALSE(v84.isHoverbike);
    REQUIRE(v84.wheelCount == 4u);
    REQUIRE(v84.activeWing.empty());

    REQUIRE_FALSE(apex.isHoverbike);
    REQUIRE(apex.wheelCount == 4u);
    REQUIRE(apex.activeWing.empty());

    REQUIRE(pulse.isHoverbike);
    REQUIRE(pulse.wheelCount == 2u);
    REQUIRE(pulse.activeWing.empty());
    REQUIRE(hasEmissiveVertices(pulse.wheel, 0.9f));
    REQUIRE(pulse.wheelOffsets[0].x == Approx(0.0f));
    REQUIRE(pulse.wheelOffsets[1].x == Approx(0.0f));
    REQUIRE(pulse.wheelOffsets[0].z < 0.0f);
    REQUIRE(pulse.wheelOffsets[1].z > 0.0f);

    REQUIRE_FALSE(hyper.isHoverbike);
    REQUIRE(hyper.wheelCount == 4u);
    checkMeshInvariants(hyper.activeWing, "Hyperion GT activeWing");
    REQUIRE(hasEmissiveVertices(hyper.activeWing, 0.9f));
    REQUIRE(hyper.activeWingRestOffset.z > 1.0f);
    REQUIRE(hyper.activeWingOverdriveOffset.y > 0.1f);
    REQUIRE(hyper.activeWingOverdrivePitchDeg < 0.0f);
}

TEST_CASE("ProceduralMeshBuilder builds all 5 distinct audio-reactive map environments",
          "[phase4][render][maps]") {
    const neon::MapMeshes outrun = neon::ProceduralMeshBuilder::buildOutrunSunsetMap();
    const neon::MapMeshes cyber = neon::ProceduralMeshBuilder::buildCyberpunkMetropolisMap();
    const neon::MapMeshes vapor = neon::ProceduralMeshBuilder::buildVaporwaveOceanMap();
    const neon::MapMeshes hyper = neon::ProceduralMeshBuilder::buildHyperspaceTunnelMap();
    const neon::MapMeshes orbital = neon::ProceduralMeshBuilder::buildOrbitalSpaceRingMap();

    // Dispatch verification
    REQUIRE(neon::ProceduralMeshBuilder::buildMapEnvironment(neon::MapId::OutrunSunset).mapId ==
            neon::MapId::OutrunSunset);
    REQUIRE(neon::ProceduralMeshBuilder::buildMapEnvironment(neon::MapId::CyberpunkMetropolis).mapId ==
            neon::MapId::CyberpunkMetropolis);
    REQUIRE(neon::ProceduralMeshBuilder::buildMapEnvironment(neon::MapId::VaporwaveOcean).mapId ==
            neon::MapId::VaporwaveOcean);
    REQUIRE(neon::ProceduralMeshBuilder::buildMapEnvironment(neon::MapId::HyperspaceTunnel).mapId ==
            neon::MapId::HyperspaceTunnel);
    REQUIRE(neon::ProceduralMeshBuilder::buildMapEnvironment(neon::MapId::OrbitalSpaceRing).mapId ==
            neon::MapId::OrbitalSpaceRing);

    struct MapCheck {
        const char* name;
        neon::MapId expectedId;
        bool expectSkySun;
        bool expectTransparentRoad;
        bool expectAuxProps;
        const neon::MapMeshes* mesh;
    };

    const std::array<MapCheck, 5> checks = {{
        {"OutrunSunset", neon::MapId::OutrunSunset, true, false, true, &outrun},
        {"CyberpunkMetropolis", neon::MapId::CyberpunkMetropolis, false, false, true, &cyber},
        {"VaporwaveOcean", neon::MapId::VaporwaveOcean, true, false, false, &vapor},
        {"HyperspaceTunnel", neon::MapId::HyperspaceTunnel, false, false, true, &hyper},
        {"OrbitalSpaceRing", neon::MapId::OrbitalSpaceRing, false, true, true, &orbital},
    }};

    std::set<std::tuple<uint32_t, uint32_t, uint32_t>> uniqueMapSignatures;

    for (const auto& entry : checks) {
        const neon::MapMeshes& m = *entry.mesh;
        INFO("Map: " << entry.name);
        REQUIRE(m.mapId == entry.expectedId);
        REQUIRE(m.corridorSpanZ == Approx(232.0f));
        REQUIRE(m.hasSkySun == entry.expectSkySun);
        REQUIRE(m.roadTransparent == entry.expectTransparentRoad);

        checkMeshInvariants(m.backdropMesh, entry.name);
        checkMeshInvariants(m.secondaryMesh, entry.name);
        checkMeshInvariants(m.corridorPropMesh, entry.name);
        checkPlacements(m.corridorPlacements, m.corridorSpanZ, entry.name);

        if (entry.expectAuxProps) {
            checkMeshInvariants(m.corridorAuxPropMesh, entry.name);
            checkPlacements(m.corridorAuxPlacements, m.corridorSpanZ, entry.name);
        } else {
            REQUIRE(m.corridorAuxPropMesh.empty() == m.corridorAuxPlacements.empty());
        }

        uniqueMapSignatures.emplace(m.backdropMesh.triangleCount(),
                                    m.secondaryMesh.triangleCount(),
                                    m.corridorPropMesh.triangleCount());
    }

    REQUIRE(uniqueMapSignatures.size() == 5u);

    // Map-specific structural checks:
    // OrbitalSpaceRing: stars both above and below y=0 + transparent glass road
    REQUIRE(orbital.roadTransparent);
    bool hasStarsAbove = false;
    bool hasStarsBelow = false;
    for (const auto& v : orbital.backdropMesh.vertices) {
        if (v.emissiveMask > 1.8f && v.pos.y > 4.0f) {
            hasStarsAbove = true;
        }
        if (v.emissiveMask > 1.8f && v.pos.y < -4.0f) {
            hasStarsBelow = true;
        }
    }
    REQUIRE(hasStarsAbove);
    REQUIRE(hasStarsBelow);

    // HyperspaceTunnel: floor clears road surface (enclosed tunnel without clipping road)
    for (const auto& v : hyper.backdropMesh.vertices) {
        if (std::fabs(v.pos.x) < 5.0f) {
            REQUIRE((v.pos.y < -0.35f || v.pos.y > 4.0f));
        }
    }
}

TEST_CASE("Catalog exposes all 4 vehicles, 5 maps, 6 neon palettes, and BPM-synced PrismaticSynth",
          "[phase4][gameplay][catalog]") {
    const neon::Catalog concreteCatalog;
    REQUIRE(neon::Catalog::kVehicleCount == 4u);
    REQUIRE(neon::Catalog::kMapCount == 5u);
    REQUIRE(neon::Catalog::kPaletteCount == 6u);

    // Vehicles (Section 6.3)
    const auto& vehicles = neon::Catalog::vehicles();
    REQUIRE(vehicles.size() == 4u);
    REQUIRE(vehicles[0].id == neon::VehicleId::Vector84);
    REQUIRE(vehicles[0].unlockCost == 0u);
    REQUIRE_FALSE(vehicles[0].isHoverbike);
    REQUIRE(vehicles[1].id == neon::VehicleId::ApexV8);
    REQUIRE(vehicles[1].unlockCost == 1500u);
    REQUIRE_FALSE(vehicles[1].isHoverbike);
    REQUIRE(vehicles[2].id == neon::VehicleId::PulseX);
    REQUIRE(vehicles[2].unlockCost == 3000u);
    REQUIRE(vehicles[2].isHoverbike);
    REQUIRE(vehicles[3].id == neon::VehicleId::HyperionGT);
    REQUIRE(vehicles[3].unlockCost == 4800u);
    REQUIRE_FALSE(vehicles[3].isHoverbike);

    for (const auto& v : vehicles) {
        REQUIRE(concreteCatalog.getVehicle(v.id).unlockCost == v.unlockCost);
        REQUIRE(neon::Catalog::findVehicleByStringId(v.stringId) == v.id);
        const auto vc = neon::Catalog::defaultVehicleColors(v.id);
        REQUIRE(vc.body.a == Approx(1.0f));
        REQUIRE(vc.trim.a == Approx(1.0f));
        REQUIRE(vc.rim.a == Approx(1.0f));
        REQUIRE(vc.trail.a == Approx(1.0f));
    }
    REQUIRE_FALSE(neon::Catalog::findVehicleByStringId("nonexistent_car").has_value());

    // Maps (Section 6.1)
    const auto& maps = neon::Catalog::maps();
    REQUIRE(maps.size() == 5u);
    REQUIRE(maps[0].id == neon::MapId::OutrunSunset);
    REQUIRE(maps[0].unlockCost == 0u);
    REQUIRE(maps[1].id == neon::MapId::CyberpunkMetropolis);
    REQUIRE(maps[1].unlockCost == 1200u);
    REQUIRE(maps[2].id == neon::MapId::VaporwaveOcean);
    REQUIRE(maps[2].unlockCost == 2200u);
    REQUIRE(maps[3].id == neon::MapId::HyperspaceTunnel);
    REQUIRE(maps[3].unlockCost == 3500u);
    REQUIRE(maps[4].id == neon::MapId::OrbitalSpaceRing);
    REQUIRE(maps[4].unlockCost == 5000u);

    for (const auto& m : maps) {
        REQUIRE(concreteCatalog.getMap(m.id).unlockCost == m.unlockCost);
        REQUIRE(neon::Catalog::findMapByStringId(m.stringId) == m.id);
    }
    REQUIRE_FALSE(neon::Catalog::findMapByStringId("nonexistent_map").has_value());

    // Palettes (Section 6.2)
    struct ExpectedPalette {
        neon::PaletteId id;
        uint32_t cost;
        bool isPrismatic;
        glm::vec4 primary;
        glm::vec4 secondary;
    };

    const std::array<ExpectedPalette, 6> expectedPalettes = {{
        {neon::PaletteId::OutrunClassic, 0u, false, hexRgba(0xFF, 0x00, 0x7F), hexRgba(0x00, 0xF0, 0xFF)},
        {neon::PaletteId::SolarFlare, 400u, false, hexRgba(0xFF, 0x5E, 0x00), hexRgba(0xFF, 0xD5, 0x00)},
        {neon::PaletteId::MatrixPulse, 600u, false, hexRgba(0x00, 0xFF, 0x66), hexRgba(0x00, 0x55, 0x22)},
        {neon::PaletteId::Ultraviolet, 800u, false, hexRgba(0x9D, 0x00, 0xFF), hexRgba(0x38, 0xB6, 0xFF)},
        {neon::PaletteId::CrimsonOverdrive, 1000u, false, hexRgba(0xFF, 0x00, 0x33), hexRgba(0xF0, 0xF8, 0xFF)},
        {neon::PaletteId::PrismaticSynth, 2000u, true, glm::vec4(0.0f), glm::vec4(0.0f)},
    }};

    const auto& palettes = neon::Catalog::palettes();
    REQUIRE(palettes.size() == 6u);
    for (std::size_t i = 0; i < expectedPalettes.size(); ++i) {
        const auto& exp = expectedPalettes[i];
        const auto& act = palettes[i];
        REQUIRE(act.id == exp.id);
        REQUIRE(act.unlockCost == exp.cost);
        REQUIRE(act.isPrismatic == exp.isPrismatic);
        REQUIRE(concreteCatalog.getPalette(exp.id).unlockCost == exp.cost);
        REQUIRE(neon::Catalog::findPaletteByStringId(act.stringId) == exp.id);

        if (!exp.isPrismatic) {
            for (int c = 0; c < 4; ++c) {
                REQUIRE(act.primaryColor[c] == Approx(exp.primary[c]).margin(1e-4f));
                REQUIRE(act.secondaryColor[c] == Approx(exp.secondary[c]).margin(1e-4f));
            }
            const neon::PaletteColors resolved =
                neon::Catalog::resolvePaletteColors(exp.id, 12.34f, 128.0f);
            for (int c = 0; c < 4; ++c) {
                REQUIRE(resolved.primary[c] == Approx(exp.primary[c]).margin(1e-4f));
                REQUIRE(resolved.secondary[c] == Approx(exp.secondary[c]).margin(1e-4f));
            }
        }
    }

    // BPM-synced PrismaticSynth cycling
    const neon::PaletteColors p0 =
        neon::Catalog::resolvePaletteColors(neon::PaletteId::PrismaticSynth, 0.0f, 120.0f);
    const neon::PaletteColors p1 =
        neon::Catalog::resolvePaletteColors(neon::PaletteId::PrismaticSynth, 1.0f, 120.0f);
    const neon::PaletteColors p2 =
        neon::Catalog::resolvePaletteColors(neon::PaletteId::PrismaticSynth, 2.0f, 120.0f);
    // At 120 BPM (2 beats/sec), 8 beats = 4.0 seconds for one full cycle
    const neon::PaletteColors pFullCycle =
        neon::Catalog::resolvePaletteColors(neon::PaletteId::PrismaticSynth, 4.0f, 120.0f);
    // At 180 BPM in 0.5s (= 1.5 beats), hue should match 90 BPM in 1.0s (= 1.5 beats)
    const neon::PaletteColors pFastBpm =
        neon::Catalog::resolvePaletteColors(neon::PaletteId::PrismaticSynth, 0.5f, 180.0f);
    const neon::PaletteColors pSlowBpm =
        neon::Catalog::resolvePaletteColors(neon::PaletteId::PrismaticSynth, 1.0f, 90.0f);

    for (const auto& pc : {p0, p1, p2, pFullCycle, pFastBpm, pSlowBpm}) {
        for (int c = 0; c < 4; ++c) {
            REQUIRE(std::isfinite(pc.primary[c]));
            REQUIRE(std::isfinite(pc.secondary[c]));
            REQUIRE(pc.primary[c] >= 0.0f);
            REQUIRE(pc.primary[c] <= 1.0f);
            REQUIRE(pc.secondary[c] >= 0.0f);
            REQUIRE(pc.secondary[c] <= 1.0f);
        }
        REQUIRE(pc.primary.a == Approx(1.0f));
        REQUIRE(pc.secondary.a == Approx(1.0f));
        // Primary and secondary colors must maintain vibrant separation
        REQUIRE(glm::length(glm::vec3(pc.primary) - glm::vec3(pc.secondary)) > 0.25f);
    }

    REQUIRE(glm::length(glm::vec3(p0.primary) - glm::vec3(p1.primary)) > 0.2f);
    REQUIRE(glm::length(glm::vec3(p1.primary) - glm::vec3(p2.primary)) > 0.2f);
    REQUIRE(glm::length(glm::vec3(p0.primary) - glm::vec3(pFullCycle.primary)) < 1e-4f);
    REQUIRE(glm::length(glm::vec3(p0.secondary) - glm::vec3(pFullCycle.secondary)) < 1e-4f);
    REQUIRE(glm::length(glm::vec3(pFastBpm.primary) - glm::vec3(pSlowBpm.primary)) < 1e-4f);
    REQUIRE(glm::length(glm::vec3(pFastBpm.secondary) - glm::vec3(pSlowBpm.secondary)) < 1e-4f);

    // Robustness against NaN / negative time / zero BPM
    const neon::PaletteColors pSafe = neon::Catalog::resolvePaletteColors(
        neon::PaletteId::PrismaticSynth, std::numeric_limits<float>::quiet_NaN(), -10.0f);
    REQUIRE(std::isfinite(pSafe.primary.r));
    REQUIRE(std::isfinite(pSafe.secondary.r));
}
