#pragma once

#include "audio/FFTProcessor.hpp"
#include "core/GameState.hpp"
#include "gameplay/Catalog.hpp"
#include "gameplay/TrackGenerator.hpp"
#include "render/Mesh.hpp"
#include "render/MeshData.hpp"
#include "render/PostProcess.hpp"
#include "render/ProceduralMeshBuilder.hpp"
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

/// std140 UBO layout bound at UBO binding point 1 for 32-band FFT + active map state.
struct alignas(16) SpectrumUniformData {
    std::array<glm::vec4, 8> fftBands{};  // 32 FFT bands [0..31] packed 4 per vec4
    glm::vec4 audioStats{0.0f};           // x: subBass, y: bass, z: mid, w: high
    glm::vec4 mapState{0.0f};             // x: mapId, y: bpm, z: beatPhase [0,1), w: corridorSpanZ
};

static_assert(sizeof(SpectrumUniformData) == 160, "SpectrumUniformData must stay 160 bytes std140");

/// Per-instance GPU data for instanced Beat Orbs & Obstacle Barriers.
struct alignas(16) EntityInstanceData {
    glm::vec4 posScale{0.0f};  // xyz: world base pos, w: uniform scale
    glm::vec4 color{1.0f};     // rgb: neon color, a: emissive intensity
    glm::vec4 extra{0.0f};     // x: yawRad, y: isObstacle (0/1), z: pulse, w: unused
};

static_assert(sizeof(MapPropPlacement) == sizeof(EntityInstanceData),
              "MapPropPlacement must match EntityInstanceData GPU attribute layout");

/// OpenGL ES 3.0 + EGL renderer managing surface lifecycle, dual UBOs (Scene + Spectrum),
/// MRT GL_RGBA16F HDR scene pass, quarter-res ping-pong Bloom, ACES Filmic composite,
/// all 4 procedural vehicles, all 5 audio-reactive map environments, and 6 neon palettes.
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

    void setGraphicsTier(GraphicsTier tier) noexcept;
    GraphicsTier graphicsTier() const noexcept { return activeTier_; }

    /// Feeds live FFT bass pulse [0, 1] from AudioEngine into shaders.
    void setAudioReactivePulse(float bassPulse, bool active) noexcept {
        audioBassPulse_ = bassPulse;
        hasLiveAudioPulse_ = active;
    }

    /// Feeds live 32-band KissFFT spectrum and song BPM into SpectrumUniforms (zero alloc).
    void setAudioReactiveState(float bassPulse,
                               bool active,
                               const SpectrumFrame* spectrum,
                               float bpm) noexcept {
        audioBassPulse_ = bassPulse;
        hasLiveAudioPulse_ = active;
        liveSpectrumPtr_ = spectrum;
        activeBpm_ = (bpm > 1.0f) ? bpm : 120.0f;
    }

    /// Sets the active Vehicle, Map, and Neon Palette (zero GPU/heap allocation per frame).
    void setActiveLoadout(VehicleId vehicleId, MapId mapId, PaletteId paletteId) noexcept {
        activeVehicleId_ = vehicleId;
        activeMapId_ = mapId;
        activePaletteId_ = paletteId;
    }

    /// Enables or disables custom per-slot vehicle colors (body, trim, rim, trail).
    void setCustomVehicleColors(bool enabled, const VehicleVisualColors& colors) noexcept {
        useCustomVehicleColors_ = enabled;
        customVehicleColors_ = colors;
    }

    bool hasCustomVehicleColors() const noexcept { return useCustomVehicleColors_; }
    const VehicleVisualColors& customVehicleColors() const noexcept { return customVehicleColors_; }

    VehicleId activeVehicleId() const noexcept { return activeVehicleId_; }
    MapId activeMapId() const noexcept { return activeMapId_; }
    PaletteId activePaletteId() const noexcept { return activePaletteId_; }

    bool isReady() const noexcept { return ready_; }
    bool needsContextReinit() const noexcept { return contextLost_; }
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
        bool uploadStatic(const MeshData& mesh,
                          const MapPropPlacement* placements,
                          std::size_t count) noexcept;
        void drawInstanced(const EntityInstanceData* instances, std::size_t count) const noexcept;
        void drawStatic(uint32_t count) const noexcept;
        void destroy() noexcept;
    };

    struct VehicleGpuAsset {
        Mesh chassis;
        Mesh wheel;
        Mesh activeWing;
        std::array<glm::vec3, 4> wheelOffsets{};
        uint32_t wheelCount = 4;
        bool isHoverbike = false;
        glm::vec3 activeWingRestOffset{0.0f};
        glm::vec3 activeWingOverdriveOffset{0.0f, 0.28f, 0.06f};
        float activeWingOverdrivePitchDeg = -14.0f;

        bool upload(const VehicleMeshes& data) noexcept;
        void destroy() noexcept;
    };

    struct MapGpuAsset {
        Shader shader;
        Mesh backdrop;
        Mesh secondary;
        InstancedEntityMesh corridorProps;
        uint32_t corridorPropCount = 0;
        InstancedEntityMesh corridorAuxProps;
        uint32_t corridorAuxPropCount = 0;
        float corridorSpanZ = 232.0f;
        bool roadTransparent = false;
        bool hasSkySun = true;

        bool upload(AAssetManager* assetManager,
                    const char* vertPath,
                    const char* fragPath,
                    const MapMeshes& data) noexcept;
        void destroy() noexcept;
    };

    bool initEgl(ANativeWindow* window);
    void destroyEgl() noexcept;
    void applySurfaceFrameRate() noexcept;
    bool createGpuResources(AAssetManager* assetManager);
    void destroyGpuResources() noexcept;
    void updateSpectrumUbo(float elapsedTimeSec, float bassPulse, const MapGpuAsset& mapAsset) noexcept;

    ANativeWindow* window_ = nullptr;
    EGLDisplay eglDisplay_ = EGL_NO_DISPLAY;
    EGLConfig eglConfig_ = nullptr;
    EGLContext eglContext_ = EGL_NO_CONTEXT;
    EGLSurface eglSurface_ = EGL_NO_SURFACE;

    int32_t width_ = 1280;
    int32_t height_ = 720;
    float densityScale_ = 2.0f;
    GraphicsTier activeTier_ = GraphicsTier::High;
    bool frameRateDirty_ = true;
    bool ready_ = false;
    bool contextLost_ = false;

    GLuint sceneUbo_ = 0;
    GLuint spectrumUbo_ = 0;
    Shader skyShader_;
    Shader roadShader_;
    Shader vehicleShader_;
    Shader entityShader_;

    Mesh skyQuadMesh_;
    Mesh roadMesh_;

    std::array<VehicleGpuAsset, Catalog::kVehicleCount> vehicleAssets_{};
    std::array<MapGpuAsset, Catalog::kMapCount> mapAssets_{};

    InstancedEntityMesh orbInstancedMesh_;
    InstancedEntityMesh obstacleInstancedMesh_;
    std::array<EntityInstanceData, kMaxEntityInstances> orbInstanceStaging_{};
    std::array<EntityInstanceData, kMaxEntityInstances> obstacleInstanceStaging_{};

    PostProcessPipeline postProcess_;

    SceneUniformData uboData_{};
    SpectrumUniformData spectrumUboData_{};

    VehicleId activeVehicleId_ = VehicleId::Vector84;
    MapId activeMapId_ = MapId::OutrunSunset;
    PaletteId activePaletteId_ = PaletteId::OutrunClassic;
    bool useCustomVehicleColors_ = false;
    VehicleVisualColors customVehicleColors_{};

    float audioBassPulse_ = 0.0f;
    bool hasLiveAudioPulse_ = false;
    const SpectrumFrame* liveSpectrumPtr_ = nullptr;
    float activeBpm_ = 108.0f;
};

}  // namespace neon
