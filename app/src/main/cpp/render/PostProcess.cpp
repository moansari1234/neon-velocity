#include "render/PostProcess.hpp"

#include "render/ProceduralMeshBuilder.hpp"

#include <android/log.h>

#include <algorithm>

namespace neon {

namespace {
constexpr const char* kLogTag = "NeonPostProcess";

void configureTexture2D(GLuint tex,
                        GLint internalFormat,
                        GLsizei width,
                        GLsizei height,
                        GLenum type) noexcept {
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, GL_RGBA, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}
}  // namespace

PostProcessPipeline::~PostProcessPipeline() {
    shutdown();
}

bool PostProcessPipeline::init(int32_t width,
                               int32_t height,
                               GraphicsTier tier,
                               AAssetManager* assetManager) {
    shutdown();
    if (!assetManager) {
        return false;
    }

    width_ = std::max(1, width);
    height_ = std::max(1, height);
    tier_ = tier;

    if (!extractShader_.loadFromAssets(assetManager,
                                       "shaders/postprocess.vert",
                                       "shaders/bloom_extract.frag") ||
        !blurShader_.loadFromAssets(assetManager,
                                    "shaders/postprocess.vert",
                                    "shaders/bloom_blur.frag") ||
        !compositeShader_.loadFromAssets(assetManager,
                                         "shaders/postprocess.vert",
                                         "shaders/composite.frag")) {
        shutdown();
        return false;
    }

    if (!quadMesh_.upload(ProceduralMeshBuilder::buildFullscreenQuad())) {
        shutdown();
        return false;
    }

    locExtractTex_ = extractShader_.uniformLocation("uEmissiveTex");
    locExtractTexel_ = extractShader_.uniformLocation("uTexelSize");
    locExtractThresh_ = extractShader_.uniformLocation("uThreshold");

    locBlurTex_ = blurShader_.uniformLocation("uTexture");
    locBlurStep_ = blurShader_.uniformLocation("uTexelStep");

    locCompSceneTex_ = compositeShader_.uniformLocation("uSceneTex");
    locCompBloomTex_ = compositeShader_.uniformLocation("uBloomTex");
    locCompEffect_ = compositeShader_.uniformLocation("uEffectValues");
    locCompTime_ = compositeShader_.uniformLocation("uTime");
    locCompAspect_ = compositeShader_.uniformLocation("uAspect");

    // Prefer true GL_RGBA16F HDR MRT buffers; gracefully fall back to GL_RGBA8 if driver lacks float FBOs.
    if (createRenderTargets(true)) {
        usingFloatFbo_ = true;
    } else {
        __android_log_print(ANDROID_LOG_WARN, kLogTag,
                            "GL_RGBA16F MRT FBO unsupported by driver; falling back to GL_RGBA8");
        destroyRenderTargets();
        if (!createRenderTargets(false)) {
            shutdown();
            return false;
        }
        usingFloatFbo_ = false;
    }

    ready_ = true;
    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                        "PostProcess initialized: %dx%d (bloom %dx%d, format=%s)",
                        width_, height_, bloomW_, bloomH_,
                        usingFloatFbo_ ? "GL_RGBA16F" : "GL_RGBA8");
    return true;
}

bool PostProcessPipeline::createRenderTargets(bool useFloatFormat) noexcept {
    const GLint internalFmt = useFloatFormat ? GL_RGBA16F : GL_RGBA8;
    const GLenum texType = useFloatFormat ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;

    bloomW_ = std::max(1, width_ / 4);
    bloomH_ = std::max(1, height_ / 4);

    // 1. MRT Scene FBO (Attachment 0: SceneColor, Attachment 1: EmissiveColor)
    glGenFramebuffers(1, &sceneFbo_);
    glGenTextures(1, &sceneTex_);
    glGenTextures(1, &emissiveTex_);
    glGenRenderbuffers(1, &depthRbo_);

    configureTexture2D(sceneTex_, internalFmt, width_, height_, texType);
    configureTexture2D(emissiveTex_, internalFmt, width_, height_, texType);

    glBindRenderbuffer(GL_RENDERBUFFER, depthRbo_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width_, height_);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneTex_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, emissiveTex_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRbo_);

    static constexpr GLenum kMrts[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, kMrts);

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        // Retry with DEPTH_COMPONENT16 if DEPTH24 fails
        glBindRenderbuffer(GL_RENDERBUFFER, depthRbo_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, width_, height_);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
        status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return false;
        }
    }

    // 2. Quarter-res Ping-Pong Bloom FBOs
    glGenFramebuffers(2, bloomFbo_.data());
    glGenTextures(2, bloomTex_.data());
    for (int i = 0; i < 2; ++i) {
        configureTexture2D(bloomTex_[i], internalFmt, bloomW_, bloomH_, texType);
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTex_[i], 0);
        static constexpr GLenum kSingleAttachment = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &kSingleAttachment);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return false;
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

void PostProcessPipeline::destroyRenderTargets() noexcept {
    if (bloomFbo_[0] != 0 || bloomFbo_[1] != 0) {
        glDeleteFramebuffers(2, bloomFbo_.data());
        bloomFbo_ = {0, 0};
    }
    if (bloomTex_[0] != 0 || bloomTex_[1] != 0) {
        glDeleteTextures(2, bloomTex_.data());
        bloomTex_ = {0, 0};
    }
    if (depthRbo_ != 0) {
        glDeleteRenderbuffers(1, &depthRbo_);
        depthRbo_ = 0;
    }
    if (emissiveTex_ != 0) {
        glDeleteTextures(1, &emissiveTex_);
        emissiveTex_ = 0;
    }
    if (sceneTex_ != 0) {
        glDeleteTextures(1, &sceneTex_);
        sceneTex_ = 0;
    }
    if (sceneFbo_ != 0) {
        glDeleteFramebuffers(1, &sceneFbo_);
        sceneFbo_ = 0;
    }
}

void PostProcessPipeline::resize(int32_t width, int32_t height) {
    const int32_t newW = std::max(1, width);
    const int32_t newH = std::max(1, height);
    if (newW == width_ && newH == height_ && ready_) {
        return;
    }
    width_ = newW;
    height_ = newH;
    destroyRenderTargets();
    if (createRenderTargets(usingFloatFbo_)) {
        ready_ = true;
    } else if (usingFloatFbo_) {
        destroyRenderTargets();
        usingFloatFbo_ = false;
        ready_ = createRenderTargets(false);
    } else {
        ready_ = false;
    }
}

void PostProcessPipeline::shutdown() noexcept {
    ready_ = false;
    destroyRenderTargets();
    quadMesh_.destroy();
    extractShader_.destroy();
    blurShader_.destroy();
    compositeShader_.destroy();
}

void PostProcessPipeline::beginScenePass() noexcept {
    if (!ready_) {
        return;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_);
    glViewport(0, 0, width_, height_);

    static constexpr GLenum kMrts[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, kMrts);

    glDepthMask(GL_TRUE);
    static constexpr GLfloat kSceneClear[4] = {0.02f, 0.015f, 0.06f, 1.0f};
    static constexpr GLfloat kEmissiveClear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glClearBufferfv(GL_COLOR, 0, kSceneClear);
    glClearBufferfv(GL_COLOR, 1, kEmissiveClear);
    glClear(GL_DEPTH_BUFFER_BIT);
}

void PostProcessPipeline::executeBloomAndComposite(const BloomConfig& config) noexcept {
    if (!ready_) {
        return;
    }

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    static constexpr GLenum kSingleBuf = GL_COLOR_ATTACHMENT0;

    // 1. Quarter-res bright extraction from Emissive MRT attachment
    glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[0]);
    glDrawBuffers(1, &kSingleBuf);
    glViewport(0, 0, bloomW_, bloomH_);

    extractShader_.bind();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, emissiveTex_);
    if (locExtractTex_ >= 0) {
        glUniform1i(locExtractTex_, 0);
    }
    if (locExtractTexel_ >= 0) {
        glUniform2f(locExtractTexel_,
                    1.0f / static_cast<float>(width_),
                    1.0f / static_cast<float>(height_));
    }
    if (locExtractThresh_ >= 0) {
        glUniform1f(locExtractThresh_, 0.30f);
    }
    quadMesh_.draw();

    // 2. Separable 9-tap Gaussian ping-pong blur scaled per GraphicsTier (Low=1, Medium=2, High=3)
    tier_ = config.tier;
    const int blurIterations = blurIterationsForTier(config.tier);
    blurShader_.bind();
    if (locBlurTex_ >= 0) {
        glUniform1i(locBlurTex_, 0);
    }
    const float invBloomW = 1.0f / static_cast<float>(bloomW_);
    const float invBloomH = 1.0f / static_cast<float>(bloomH_);

    for (int iter = 0; iter < blurIterations; ++iter) {
        // Horizontal pass: bloomTex_[0] -> bloomFbo_[1]
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[1]);
        glBindTexture(GL_TEXTURE_2D, bloomTex_[0]);
        if (locBlurStep_ >= 0) {
            glUniform2f(locBlurStep_, invBloomW, 0.0f);
        }
        quadMesh_.draw();

        // Vertical pass: bloomTex_[1] -> bloomFbo_[0]
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[0]);
        glBindTexture(GL_TEXTURE_2D, bloomTex_[1]);
        if (locBlurStep_ >= 0) {
            glUniform2f(locBlurStep_, 0.0f, invBloomH);
        }
        quadMesh_.draw();
    }

    // 3. Composite + ACES Filmic Tonemap + Overdrive Chromatic Aberration & Speed Lines -> Screen FBO 0
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);

    compositeShader_.bind();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTex_);
    if (locCompSceneTex_ >= 0) {
        glUniform1i(locCompSceneTex_, 0);
    }

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloomTex_[0]);
    if (locCompBloomTex_ >= 0) {
        glUniform1i(locCompBloomTex_, 1);
    }

    if (locCompEffect_ >= 0) {
        glUniform4f(locCompEffect_,
                    config.bloomIntensity,
                    config.overdriveFactor,
                    config.hitFlashFactor,
                    config.chromaticAberrationMax);
    }
    if (locCompTime_ >= 0) {
        glUniform1f(locCompTime_, config.elapsedTimeSec);
    }
    if (locCompAspect_ >= 0) {
        glUniform1f(locCompAspect_, config.aspectRatio);
    }
    quadMesh_.draw();

    // Restore clean GL texture & VAO state for Dear ImGui UI Pass
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
}

}  // namespace neon
