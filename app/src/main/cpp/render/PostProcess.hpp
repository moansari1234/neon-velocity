#pragma once

#include "core/GameState.hpp"

#include <array>
#include <cstdint>

#ifdef __ANDROID__
#include "render/Mesh.hpp"
#include "render/Shader.hpp"
#include <GLES3/gl3.h>
#endif

struct AAssetManager;

namespace neon {

/// Configuration for Phase 3 MRT RGBA16F Bloom + ACES Filmic Tonemap pipeline.
struct BloomConfig {
    GraphicsTier tier = GraphicsTier::High;
    float bloomIntensity = 0.85f;
    float overdriveFactor = 0.0f;
    float hitFlashFactor = 0.0f;
    float chromaticAberrationMax = 0.004f;
    float elapsedTimeSec = 0.0f;
    float aspectRatio = 1.777f;
};

/// Offscreen MRT HDR scene FBO (GL_RGBA16F Scene + Emissive), quarter-res ping-pong
/// 9-tap Gaussian bloom, and ACES Filmic + Overdrive chromatic aberration composite pass.
/// Zero heap allocations per frame.
class PostProcessPipeline {
public:
    PostProcessPipeline() noexcept = default;
    ~PostProcessPipeline();

    PostProcessPipeline(const PostProcessPipeline&) = delete;
    PostProcessPipeline& operator=(const PostProcessPipeline&) = delete;

    static constexpr int blurIterationsForTier(GraphicsTier tier) noexcept {
        switch (tier) {
            case GraphicsTier::Low:    return 1;
            case GraphicsTier::Medium: return 2;
            case GraphicsTier::High:   return 3;
        }
        return 2;
    }

    bool init(int32_t width, int32_t height, GraphicsTier tier, AAssetManager* assetManager);
    void resize(int32_t width, int32_t height);
    void shutdown() noexcept;

    void beginScenePass() noexcept;
    void executeBloomAndComposite(const BloomConfig& config) noexcept;

    bool isReady() const noexcept { return ready_; }
    bool isHdr16F() const noexcept { return usingFloatFbo_; }

private:
#ifdef __ANDROID__
    bool createRenderTargets(bool useFloatFormat) noexcept;
    void destroyRenderTargets() noexcept;

    GLuint sceneFbo_ = 0;
    GLuint sceneTex_ = 0;
    GLuint emissiveTex_ = 0;
    GLuint depthRbo_ = 0;

    std::array<GLuint, 2> bloomFbo_{0, 0};
    std::array<GLuint, 2> bloomTex_{0, 0};

    Shader extractShader_;
    Shader blurShader_;
    Shader compositeShader_;
    Mesh quadMesh_;

    GLint locExtractTex_ = -1;
    GLint locExtractTexel_ = -1;
    GLint locExtractThresh_ = -1;

    GLint locBlurTex_ = -1;
    GLint locBlurStep_ = -1;

    GLint locCompSceneTex_ = -1;
    GLint locCompBloomTex_ = -1;
    GLint locCompEffect_ = -1;
    GLint locCompTime_ = -1;
    GLint locCompAspect_ = -1;
#endif

    int32_t width_ = 1280;
    int32_t height_ = 720;
    int32_t bloomW_ = 320;
    int32_t bloomH_ = 180;
    GraphicsTier tier_ = GraphicsTier::High;
    bool ready_ = false;
    bool usingFloatFbo_ = false;
};

}  // namespace neon
