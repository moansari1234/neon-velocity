#pragma once

#include "core/GameState.hpp"
#include "gameplay/TrackGenerator.hpp"
#include "render/Mesh.hpp"
#include "render/MeshData.hpp"
#include "render/PostProcess.hpp"
#include "render/Shader.hpp"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <glm/glm.hpp>

#include <array>
#include <cstdint>

struct ANativeWindow;
struct AAssetManager;

namespace neon {

class Camera;
class ParticleSystem;
class RaceSession;
class VehicleController;

/// std140 UBO layout bound at UBO binding point 0 across all scene shaders.
struct alignas(16) SceneUniformData {
    glm::mat4 viewProj{1.0f};
    glm::vec4 trackParams{0.0f};     // x: uCarZ, y: uTrackCurveX, z: uTrackCurveY, w: uTrackWaveAmp
    glm::vec4 timeParams{0.0f};      // x: uTrackPhase, y: uScrollZ, z: uTime, w: uBassPulse
    glm::vec4 primaryColor{1.0f, 0.0f, 0.498f, 1.0f};    // #FF007F Outrun Magenta
    glm::vec4 secondaryColor{0.0f, 0.941f, 1.0f, 1.0f};  // #00F0FF Electric Cyan
    glm::vec4 cameraPos{0.0f, 2.45f, 5.85f, 1.777f};     // xyz: pos, w: aspectRatio
    glm::vec4 effectParams{0.0f};    // x: overdrive, y: hitFlash, z: invulnAlpha, w: smoothEnergy
};

static_assert(sizeof(SceneUniformData) == 160, "SceneUniformData must stay 160 bytes std140");

/// Per-instance GPU data for instanced Beat Orbs & Obstacle Barriers.
struct alignas(16) EntityInstanceData {
    glm::vec4 posScale{0.0f};  // xyz: world base pos, w: uniform scale
    glm::vec4 color{1.0f};     // rgb: neon color, a: emissive intensity
    glm::vec4 extra{0.0f};     // x: yawRad, y: isObstacle (0/1), z: pulse, w: unused
};

/// OpenGL ES 3.0 + EGL renderer managing surface lifecycle, shared UBO,
/// MRT GL_RGBA16F HDR scene pass, quarter-res ping-pong Bloom, ACES Filmic composite,
/// instanced orbs/obstacles, vehicle, and GPU-instanced particles.
class Renderer {
public:
    static constexpr std::size_t kMaxEntityInstances = 128;

    Renderer() noexcept = default;
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool init(ANativeWindow* window, AAssetManager* assetManager);
    void resize(int32_t width, int32_t height);
    void shutdown() noexcept;

    void beginFrame() noexcept;
    void renderScene(const VehicleController& vehicle,
                     const Camera& camera,
                     const TrackCurveState& trackCurve,
                     const RaceSession& session,
                     ParticleSystem& particles,
                     double audioTimeSec,
                     float alpha,
                     float elapsedTimeSec,
                     GraphicsTier tier = GraphicsTier::High) noexcept;
    void endFrame() noexcept;

    void setDensityScale(float densityScale) noexcept {
        densityScale_ = (densityScale > 0.5f) ? densityScale : 1.0f;
    }

    /// Feeds live FFT bass pulse [0, 1] from AudioEngine into road shaders.
    void setAudioReactivePulse(float bassPulse, bool active) noexcept {
        audioBassPulse_ = bassPulse;
        hasLiveAudioPulse_ = active;
    }

    bool isReady() const noexcept { return ready_; }
    bool isPostProcessHdr16F() const noexcept { return postProcess_.isHdr16F(); }
    int32_t width() const noexcept { return width_; }
    int32_t height() const noexcept { return height_; }
    float densityScale() const noexcept { return densityScale_; }

private:
    struct InstancedEntityMesh {
        GLuint vao = 0;
        GLuint vbo = 0;
        GLuint ebo = 0;
        GLuint instVbo = 0;
        uint32_t indexCount = 0;

        bool upload(const MeshData& mesh, std::size_t maxInstances) noexcept;
        void drawInstanced(const EntityInstanceData* instances, std::size_t count) const noexcept;
        void destroy() noexcept;
    };

    bool initEgl(ANativeWindow* window);
    void destroyEgl() noexcept;
    bool createGpuResources(AAssetManager* assetManager);
    void destroyGpuResources() noexcept;

    EGLDisplay eglDisplay_ = EGL_NO_DISPLAY;
    EGLConfig eglConfig_ = nullptr;
    EGLContext eglContext_ = EGL_NO_CONTEXT;
    EGLSurface eglSurface_ = EGL_NO_SURFACE;

    int32_t width_ = 1280;
    int32_t height_ = 720;
    float densityScale_ = 2.0f;
    bool ready_ = false;

    GLuint sceneUbo_ = 0;
    Shader skyShader_;
    Shader roadShader_;
    Shader vehicleShader_;
    Shader entityShader_;

    Mesh skyQuadMesh_;
    Mesh roadMesh_;
    Mesh vehicleChassisMesh_;
    Mesh vehicleWheelMesh_;
    std::array<glm::vec3, 4> wheelOffsets_{};

    InstancedEntityMesh orbInstancedMesh_;
    InstancedEntityMesh obstacleInstancedMesh_;
    std::array<EntityInstanceData, kMaxEntityInstances> orbInstanceStaging_{};
    std::array<EntityInstanceData, kMaxEntityInstances> obstacleInstanceStaging_{};

    PostProcessPipeline postProcess_;

    SceneUniformData uboData_{};
    float audioBassPulse_ = 0.0f;
    bool hasLiveAudioPulse_ = false;
};

}  // namespace neon
