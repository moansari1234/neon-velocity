#pragma once

#include <cstdint>

namespace neon {

/// Selectable gameplay race modes with exact multipliers from HANDOFF.md Section 5.3.
enum class RaceModeId : uint8_t {
    Standard = 0,
    Zen,
    Hardcore,
    Cinematic
};

inline constexpr std::size_t kRaceModeCount = 4;

constexpr RaceModeId raceModeFromIndex(std::size_t index) noexcept {
    constexpr RaceModeId kModes[kRaceModeCount] = {
        RaceModeId::Standard,
        RaceModeId::Zen,
        RaceModeId::Hardcore,
        RaceModeId::Cinematic,
    };
    return kModes[index % kRaceModeCount];
}

/// Immutable configuration rules and multipliers for a RaceMode.
struct RaceModeConfig {
    RaceModeId id = RaceModeId::Standard;
    const char* name = "Standard";
    float speedMultiplier = 1.0f;
    float obstacleDensity = 1.0f;
    float initialShield = 1.0f;
    float hitShieldPenalty = 0.25f;
    float orbShieldRegen = 0.02f;
    float hitWindowScale = 1.0f;
    float creditMultiplier = 1.0f;
    float xpMultiplier = 1.0f;
    bool hasFailRule = true;
    bool isAutopilot = false;
    bool isMinimalHud = false;
    int32_t hardcoreRechargeBeats = 0;
};

/// Returns the canonical configuration for a given RaceModeId.
constexpr RaceModeConfig getRaceModeConfig(RaceModeId id) noexcept {
    switch (id) {
        case RaceModeId::Standard:
            return RaceModeConfig{
                .id = RaceModeId::Standard,
                .name = "Standard",
                .speedMultiplier = 1.00f,
                .obstacleDensity = 1.00f,
                .initialShield = 1.00f,
                .hitShieldPenalty = 0.25f,
                .orbShieldRegen = 0.02f,
                .hitWindowScale = 1.00f,
                .creditMultiplier = 1.00f,
                .xpMultiplier = 1.00f,
                .hasFailRule = true,
                .isAutopilot = false,
                .isMinimalHud = false,
                .hardcoreRechargeBeats = 0,
            };
        case RaceModeId::Zen:
            return RaceModeConfig{
                .id = RaceModeId::Zen,
                .name = "Zen",
                .speedMultiplier = 0.85f,
                .obstacleDensity = 0.00f,
                .initialShield = 1.00f,
                .hitShieldPenalty = 0.00f,
                .orbShieldRegen = 0.00f,
                .hitWindowScale = 1.00f,
                .creditMultiplier = 0.65f,
                .xpMultiplier = 0.65f,
                .hasFailRule = false,
                .isAutopilot = false,
                .isMinimalHud = false,
                .hardcoreRechargeBeats = 0,
            };
        case RaceModeId::Hardcore:
            return RaceModeConfig{
                .id = RaceModeId::Hardcore,
                .name = "Hardcore",
                .speedMultiplier = 1.25f,
                .obstacleDensity = 1.35f,
                .initialShield = 1.00f,
                .hitShieldPenalty = 1.00f,
                .orbShieldRegen = 0.00f,
                .hitWindowScale = 0.85f,
                .creditMultiplier = 1.50f,
                .xpMultiplier = 1.50f,
                .hasFailRule = true,
                .isAutopilot = false,
                .isMinimalHud = false,
                .hardcoreRechargeBeats = 40,
            };
        case RaceModeId::Cinematic:
            return RaceModeConfig{
                .id = RaceModeId::Cinematic,
                .name = "Cinematic",
                .speedMultiplier = 0.95f,
                .obstacleDensity = 0.00f,
                .initialShield = 1.00f,
                .hitShieldPenalty = 0.00f,
                .orbShieldRegen = 0.00f,
                .hitWindowScale = 1.00f,
                .creditMultiplier = 0.25f,
                .xpMultiplier = 0.25f,
                .hasFailRule = false,
                .isAutopilot = true,
                .isMinimalHud = true,
                .hardcoreRechargeBeats = 0,
            };
    }
    return getRaceModeConfig(RaceModeId::Standard);
}

}  // namespace neon
