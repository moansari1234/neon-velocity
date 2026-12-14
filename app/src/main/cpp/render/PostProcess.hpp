#pragma once

#include "core/GameState.hpp"

#include <cstdint>

namespace neon {

/// Configuration for Phase 3 MRT RGBA16F Bloom + ACES Filmic Tonemap pipeline.
struct BloomConfig {
    GraphicsTier tier = GraphicsTier::High;
    float bloomIntensity = 0.85f;
    float overdriveFactor = 0.0f;
    float hitFlashFactor = 0.0f;
    float chromaticAberrationMax = 0.004f;
};

/// Stub interface for Phase 3 offscreen MRT HDR scene FBO, ping-pong downsampled bloom,
/// and composite post-processing pass.
class PostProcessPipeline {
public:
    virtual ~PostProcessPipeline() = default;

    virtual bool init(int32_t width, int32_t height, GraphicsTier tier) = 0;
    virtual void resize(int32_t width, int32_t height) = 0;
    virtual void shutdown() noexcept = 0;
    virtual void beginScenePass() noexcept = 0;
    virtual void executeBloomAndComposite(const BloomConfig& config) noexcept = 0;
};

}  // namespace neon
