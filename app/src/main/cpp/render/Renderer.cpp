#include "render/Renderer.hpp"

#include "gameplay/RaceSession.hpp"
#include "gameplay/VehicleController.hpp"
#include "render/Camera.hpp"
#include "render/ParticleSystem.hpp"

#include <android/log.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace neon {

namespace {
constexpr const char* kLogTag = "NeonRenderer";

using SetFrameRateFn = int32_t (*)(ANativeWindow*, float, int8_t);
SetFrameRateFn resolveSetFrameRateFn() noexcept {
    static SetFrameRateFn fn = reinterpret_cast<SetFrameRateFn>(
        dlsym(RTLD_DEFAULT, "ANativeWindow_setFrameRate"));
    return fn;
}

struct MapShaderPaths {
    const char* vertPath;
    const char* fragPath;
};

constexpr std::array<MapShaderPaths, Catalog::kMapCount> kMapShaderPaths = {{
    {"shaders/map_outrun.vert", "shaders/map_outrun.frag"},
    {"shaders/map_cyberpunk.vert", "shaders/map_cyberpunk.frag"},
    {"shaders/map_vaporwave.vert", "shaders/map_vaporwave.frag"},
    {"shaders/map_hyperspace.vert", "shaders/map_hyperspace.frag"},
    {"shaders/map_orbital.vert", "shaders/map_orbital.frag"},
}};

void configureInstancedAttributes() noexcept {
    constexpr GLsizei vStride = static_cast<GLsizei>(sizeof(Vertex));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, vStride,
                          reinterpret_cast<const void*>(offsetof(Vertex, pos)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, vStride,
                          reinterpret_cast<const void*>(offsetof(Vertex, normal)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, vStride,
                          reinterpret_cast<const void*>(offsetof(Vertex, uv)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, vStride,
                          reinterpret_cast<const void*>(offsetof(Vertex, emissiveMask)));
}

void configureInstanceBufferAttributes() noexcept {
    constexpr GLsizei iStride = static_cast<GLsizei>(sizeof(EntityInstanceData));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, iStride,
                          reinterpret_cast<const void*>(offsetof(EntityInstanceData, posScale)));
    glVertexAttribDivisor(4, 1);

    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, iStride,
                          reinterpret_cast<const void*>(offsetof(EntityInstanceData, color)));
    glVertexAttribDivisor(5, 1);

    glEnableVertexAttribArray(6);
    glVertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, iStride,
                          reinterpret_cast<const void*>(offsetof(EntityInstanceData, extra)));
    glVertexAttribDivisor(6, 1);
}
}  // namespace

bool Renderer::InstancedEntityMesh::upload(const MeshData& mesh,
                                           std::size_t maxInstances) noexcept {
    destroy();
    if (mesh.empty() || maxInstances == 0) {
        return false;
    }

    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ebo);
    glGenBuffers(1, &instVbo);

    glBindVertexArray(vao);

    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(Vertex)),
                 mesh.vertices.data(),
                 GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(uint32_t)),
                 mesh.indices.data(),
                 GL_STATIC_DRAW);

    configureInstancedAttributes();

    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(maxInstances * sizeof(EntityInstanceData)),
                 nullptr,
                 GL_DYNAMIC_DRAW);

    configureInstanceBufferAttributes();

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    indexCount = static_cast<uint32_t>(mesh.indices.size());
    return true;
}

bool Renderer::InstancedEntityMesh::uploadStatic(const MeshData& mesh,
                                                 const MapPropPlacement* placements,
                                                 std::size_t count) noexcept {
    destroy();
    if (mesh.empty() || !placements || count == 0) {
        return true;  // Optional layer
    }

    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ebo);
    glGenBuffers(1, &instVbo);

    glBindVertexArray(vao);

    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(Vertex)),
                 mesh.vertices.data(),
                 GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(uint32_t)),
                 mesh.indices.data(),
                 GL_STATIC_DRAW);

    configureInstancedAttributes();

    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(count * sizeof(MapPropPlacement)),
                 placements,
                 GL_STATIC_DRAW);

    configureInstanceBufferAttributes();

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    indexCount = static_cast<uint32_t>(mesh.indices.size());
    return true;
}

void Renderer::InstancedEntityMesh::drawInstanced(const EntityInstanceData* instances,
                                                  std::size_t count) const noexcept {
    if (vao == 0 || indexCount == 0 || !instances || count == 0) {
        return;
    }
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    glBufferSubData(GL_ARRAY_BUFFER,
                    0,
                    static_cast<GLsizeiptr>(count * sizeof(EntityInstanceData)),
                    instances);
    glDrawElementsInstanced(GL_TRIANGLES,
                            static_cast<GLsizei>(indexCount),
                            GL_UNSIGNED_INT,
                            nullptr,
                            static_cast<GLsizei>(count));
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Renderer::InstancedEntityMesh::drawStatic(uint32_t count) const noexcept {
    if (vao == 0 || indexCount == 0 || count == 0) {
        return;
    }
    glBindVertexArray(vao);
    glDrawElementsInstanced(GL_TRIANGLES,
                            static_cast<GLsizei>(indexCount),
                            GL_UNSIGNED_INT,
                            nullptr,
                            static_cast<GLsizei>(count));
}

void Renderer::InstancedEntityMesh::destroy() noexcept {
    if (instVbo != 0) {
        glDeleteBuffers(1, &instVbo);
        instVbo = 0;
    }
    if (ebo != 0) {
        glDeleteBuffers(1, &ebo);
        ebo = 0;
    }
    if (vbo != 0) {
        glDeleteBuffers(1, &vbo);
        vbo = 0;
    }
    if (vao != 0) {
        glDeleteVertexArrays(1, &vao);
        vao = 0;
    }
    indexCount = 0;
}

bool Renderer::VehicleGpuAsset::upload(const VehicleMeshes& data) noexcept {
    destroy();
    if (!chassis.upload(data.chassis) || !wheel.upload(data.wheel)) {
        destroy();
        return false;
    }
    if (!data.activeWing.empty() && !activeWing.upload(data.activeWing)) {
        destroy();
        return false;
    }
    wheelOffsets = data.wheelOffsets;
    wheelCount = std::min<uint32_t>(data.wheelCount, 4u);
    isHoverbike = data.isHoverbike;
    activeWingRestOffset = data.activeWingRestOffset;
    activeWingOverdriveOffset = data.activeWingOverdriveOffset;
    activeWingOverdrivePitchDeg = data.activeWingOverdrivePitchDeg;
    return true;
}

void Renderer::VehicleGpuAsset::destroy() noexcept {
    chassis.destroy();
    wheel.destroy();
    activeWing.destroy();
    wheelCount = 0;
    isHoverbike = false;
}

bool Renderer::MapGpuAsset::upload(AAssetManager* assetManager,
                                   const char* vertPath,
                                   const char* fragPath,
                                   const MapMeshes& data) noexcept {
    destroy();
    if (!shader.loadFromAssets(assetManager, vertPath, fragPath)) {
        destroy();
        return false;
    }
    if (!backdrop.upload(data.backdropMesh) || !secondary.upload(data.secondaryMesh)) {
        destroy();
        return false;
    }

    if (!data.corridorPropMesh.empty() && !data.corridorPlacements.empty()) {
        if (!corridorProps.uploadStatic(data.corridorPropMesh,
                                        data.corridorPlacements.data(),
                                        data.corridorPlacements.size())) {
            destroy();
            return false;
        }
        corridorPropCount = static_cast<uint32_t>(data.corridorPlacements.size());
    }

    if (!data.corridorAuxPropMesh.empty() && !data.corridorAuxPlacements.empty()) {
        if (!corridorAuxProps.uploadStatic(data.corridorAuxPropMesh,
                                           data.corridorAuxPlacements.data(),
                                           data.corridorAuxPlacements.size())) {
            destroy();
            return false;
        }
        corridorAuxPropCount = static_cast<uint32_t>(data.corridorAuxPlacements.size());
    }

    corridorSpanZ = (data.corridorSpanZ > 1.0f) ? data.corridorSpanZ : 232.0f;
    roadTransparent = data.roadTransparent;
    hasSkySun = data.hasSkySun;
    return true;
}

void Renderer::MapGpuAsset::destroy() noexcept {
    corridorProps.destroy();
    corridorAuxProps.destroy();
    corridorPropCount = 0;
    corridorAuxPropCount = 0;
    backdrop.destroy();
    secondary.destroy();
    shader.destroy();
}

Renderer::~Renderer() {
    shutdown();
}

bool Renderer::init(ANativeWindow* window, AAssetManager* assetManager) {
    shutdown();
    contextLost_ = false;
    if (!window || !assetManager) {
        return false;
    }

    if (!initEgl(window)) {
        return false;
    }

    EGLint w = 0;
    EGLint h = 0;
    eglQuerySurface(eglDisplay_, eglSurface_, EGL_WIDTH, &w);
    eglQuerySurface(eglDisplay_, eglSurface_, EGL_HEIGHT, &h);
    if (w <= 0) {
        w = ANativeWindow_getWidth(window);
    }
    if (h <= 0) {
        h = ANativeWindow_getHeight(window);
    }
    width_ = std::max(1, static_cast<int32_t>(w));
    height_ = std::max(1, static_cast<int32_t>(h));

    if (!createGpuResources(assetManager)) {
        shutdown();
        return false;
    }

    glViewport(0, 0, width_, height_);
    ready_ = true;
    applySurfaceFrameRate();
    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                        "Renderer initialized: %dx%d (GL: %s)",
                        width_, height_,
                        reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    return true;
}

void Renderer::setGraphicsTier(GraphicsTier tier) noexcept {
    if (tier != activeTier_) {
        activeTier_ = tier;
        frameRateDirty_ = true;
    }
}

void Renderer::applySurfaceFrameRate() noexcept {
    if (!ready_ || eglDisplay_ == EGL_NO_DISPLAY || window_ == nullptr) {
        return;
    }
    eglSwapInterval(eglDisplay_, 1);
    if (SetFrameRateFn fn = resolveSetFrameRateFn(); fn != nullptr) {
        const float targetHz = (activeTier_ == GraphicsTier::High) ? 120.0f : 60.0f;
        (void)fn(window_, targetHz, 0);
    }
    frameRateDirty_ = false;
}

void Renderer::resize(int32_t width, int32_t height) {
    if (!ready_ || eglDisplay_ == EGL_NO_DISPLAY ||
        eglSurface_ == EGL_NO_SURFACE || eglContext_ == EGL_NO_CONTEXT) {
        return;
    }
    if (eglGetCurrentContext() != eglContext_) {
        if (!eglMakeCurrent(eglDisplay_, eglSurface_, eglSurface_, eglContext_)) {
            ready_ = false;
            contextLost_ = true;
            return;
        }
    }
    if (width <= 0 || height <= 0) {
        EGLint ew = 0;
        EGLint eh = 0;
        eglQuerySurface(eglDisplay_, eglSurface_, EGL_WIDTH, &ew);
        eglQuerySurface(eglDisplay_, eglSurface_, EGL_HEIGHT, &eh);
        if (width <= 0) {
            width = ew;
        }
        if (height <= 0) {
            height = eh;
        }
    }
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    postProcess_.resize(width_, height_);
    if (!postProcess_.isReady()) {
        ready_ = false;
        return;
    }
    glViewport(0, 0, width_, height_);
}

void Renderer::shutdown() noexcept {
    ready_ = false;
    destroyGpuResources();
    destroyEgl();
}

bool Renderer::initEgl(ANativeWindow* window) {
    if (!window) {
        return false;
    }
    window_ = window;
    frameRateDirty_ = true;

    eglDisplay_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (eglDisplay_ == EGL_NO_DISPLAY) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "eglGetDisplay failed");
        window_ = nullptr;
        return false;
    }

    EGLint major = 0;
    EGLint minor = 0;
    if (!eglInitialize(eglDisplay_, &major, &minor)) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "eglInitialize failed");
        eglDisplay_ = EGL_NO_DISPLAY;
        window_ = nullptr;
        return false;
    }

    const EGLint attribsMsaa[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_BLUE_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_RED_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24,
        EGL_SAMPLE_BUFFERS, 1,
        EGL_SAMPLES, 4,
        EGL_NONE
    };
    const EGLint attribsFallback[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_BLUE_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_RED_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 16,
        EGL_NONE
    };

    EGLint numConfigs = 0;
    if (!eglChooseConfig(eglDisplay_, attribsMsaa, &eglConfig_, 1, &numConfigs) ||
        numConfigs == 0) {
        if (!eglChooseConfig(eglDisplay_, attribsFallback, &eglConfig_, 1, &numConfigs) ||
            numConfigs == 0) {
            __android_log_print(ANDROID_LOG_ERROR, kLogTag, "eglChooseConfig failed");
            destroyEgl();
            return false;
        }
    }

    EGLint nativeVisualId = 0;
    if (eglGetConfigAttrib(eglDisplay_, eglConfig_, EGL_NATIVE_VISUAL_ID, &nativeVisualId)) {
        ANativeWindow_setBuffersGeometry(window, 0, 0, nativeVisualId);
    }

    const EGLint contextAttribs[] = {
        EGL_CONTEXT_CLIENT_VERSION, 3,
        EGL_NONE
    };
    eglContext_ = eglCreateContext(eglDisplay_, eglConfig_, EGL_NO_CONTEXT, contextAttribs);
    if (eglContext_ == EGL_NO_CONTEXT) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "eglCreateContext failed");
        destroyEgl();
        return false;
    }

    eglSurface_ = eglCreateWindowSurface(eglDisplay_, eglConfig_, window, nullptr);
    if (eglSurface_ == EGL_NO_SURFACE) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "eglCreateWindowSurface failed");
        destroyEgl();
        return false;
    }

    if (!eglMakeCurrent(eglDisplay_, eglSurface_, eglSurface_, eglContext_)) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "eglMakeCurrent failed");
        destroyEgl();
        return false;
    }

    eglSwapInterval(eglDisplay_, 1);
    return true;
}

void Renderer::destroyEgl() noexcept {
    if (eglDisplay_ != EGL_NO_DISPLAY) {
        eglMakeCurrent(eglDisplay_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (eglSurface_ != EGL_NO_SURFACE) {
            eglDestroySurface(eglDisplay_, eglSurface_);
            eglSurface_ = EGL_NO_SURFACE;
        }
        if (eglContext_ != EGL_NO_CONTEXT) {
            eglDestroyContext(eglDisplay_, eglContext_);
            eglContext_ = EGL_NO_CONTEXT;
        }
        eglTerminate(eglDisplay_);
        eglDisplay_ = EGL_NO_DISPLAY;
    }
    eglConfig_ = nullptr;
    window_ = nullptr;
    frameRateDirty_ = true;
}

bool Renderer::createGpuResources(AAssetManager* assetManager) {
    if (!skyShader_.loadFromAssets(assetManager, "shaders/sky.vert", "shaders/sky.frag") ||
        !roadShader_.loadFromAssets(assetManager, "shaders/road.vert", "shaders/road.frag") ||
        !vehicleShader_.loadFromAssets(assetManager, "shaders/vehicle.vert", "shaders/vehicle.frag") ||
        !entityShader_.loadFromAssets(assetManager, "shaders/entity.vert", "shaders/entity.frag")) {
        return false;
    }

    glGenBuffers(1, &sceneUbo_);
    glBindBuffer(GL_UNIFORM_BUFFER, sceneUbo_);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(SceneUniformData), nullptr, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, sceneUbo_);

    glGenBuffers(1, &spectrumUbo_);
    glBindBuffer(GL_UNIFORM_BUFFER, spectrumUbo_);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(SpectrumUniformData), nullptr, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, spectrumUbo_);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    if (!skyQuadMesh_.upload(ProceduralMeshBuilder::buildFullscreenQuad())) {
        return false;
    }
    if (!roadMesh_.upload(ProceduralMeshBuilder::buildRoadRibbon())) {
        return false;
    }

    for (std::size_t v = 0; v < Catalog::kVehicleCount; ++v) {
        const VehicleId vid = static_cast<VehicleId>(v);
        if (!vehicleAssets_[v].upload(ProceduralMeshBuilder::buildVehicle(vid))) {
            __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Failed to upload vehicle %zu", v);
            return false;
        }
    }

    for (std::size_t m = 0; m < Catalog::kMapCount; ++m) {
        const MapId mid = static_cast<MapId>(m);
        const MapMeshes mapData = ProceduralMeshBuilder::buildMapEnvironment(mid);
        if (!mapAssets_[m].upload(assetManager,
                                  kMapShaderPaths[m].vertPath,
                                  kMapShaderPaths[m].fragPath,
                                  mapData)) {
            __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Failed to upload map %zu", m);
            return false;
        }
    }

    if (!orbInstancedMesh_.upload(ProceduralMeshBuilder::buildBeatOrb(), kMaxEntityInstances) ||
        !obstacleInstancedMesh_.upload(ProceduralMeshBuilder::buildObstacleBarrier(),
                                       kMaxEntityInstances)) {
        return false;
    }

    if (!postProcess_.init(width_, height_, activeTier_, assetManager)) {
        return false;
    }

    return true;
}

void Renderer::destroyGpuResources() noexcept {
    if (eglContext_ != EGL_NO_CONTEXT && eglDisplay_ != EGL_NO_DISPLAY) {
        const bool isCurrent =
            (eglGetCurrentContext() == eglContext_) ||
            (eglSurface_ != EGL_NO_SURFACE &&
             eglMakeCurrent(eglDisplay_, eglSurface_, eglSurface_, eglContext_) == EGL_TRUE);
        if (isCurrent) {
            postProcess_.shutdown();
            orbInstancedMesh_.destroy();
            obstacleInstancedMesh_.destroy();

            for (auto& v : vehicleAssets_) {
                v.destroy();
            }
            for (auto& m : mapAssets_) {
                m.destroy();
            }

            skyQuadMesh_.destroy();
            roadMesh_.destroy();

            skyShader_.destroy();
            roadShader_.destroy();
            vehicleShader_.destroy();
            entityShader_.destroy();

            if (spectrumUbo_ != 0) {
                glDeleteBuffers(1, &spectrumUbo_);
                spectrumUbo_ = 0;
            }
            if (sceneUbo_ != 0) {
                glDeleteBuffers(1, &sceneUbo_);
                sceneUbo_ = 0;
            }
        }
    }
}

void Renderer::beginFrame() noexcept {
    if (!ready_ || eglDisplay_ == EGL_NO_DISPLAY ||
        eglSurface_ == EGL_NO_SURFACE || eglContext_ == EGL_NO_CONTEXT) {
        return;
    }
    if (frameRateDirty_) {
        applySurfaceFrameRate();
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);
    glClearColor(0.02f, 0.015f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::updateSpectrumUbo(float elapsedTimeSec,
                                 float bassPulse,
                                 const MapGpuAsset& mapAsset) noexcept {
    const float bpm = std::clamp(activeBpm_, 40.0f, 240.0f);
    const float beatsElapsed = std::max(0.0f, elapsedTimeSec) * (bpm / 60.0f);
    const float beatPhase = beatsElapsed - std::floor(beatsElapsed);

    if (hasLiveAudioPulse_ && liveSpectrumPtr_ != nullptr) {
        for (std::size_t g = 0; g < 8u; ++g) {
            const std::size_t base = g * 4u;
            spectrumUboData_.fftBands[g] = glm::vec4(
                std::clamp(liveSpectrumPtr_->bands[base + 0u], 0.0f, 1.5f),
                std::clamp(liveSpectrumPtr_->bands[base + 1u], 0.0f, 1.5f),
                std::clamp(liveSpectrumPtr_->bands[base + 2u], 0.0f, 1.5f),
                std::clamp(liveSpectrumPtr_->bands[base + 3u], 0.0f, 1.5f));
        }
        spectrumUboData_.audioStats = glm::vec4(
            std::clamp(liveSpectrumPtr_->subBass, 0.0f, 1.5f),
            std::clamp(liveSpectrumPtr_->bass, 0.0f, 1.5f),
            std::clamp(liveSpectrumPtr_->mid, 0.0f, 1.5f),
            std::clamp(liveSpectrumPtr_->high, 0.0f, 1.5f));
    } else {
        // Gentle idle synthwave analyzer motion when audio is paused or loading.
        for (std::size_t b = 0; b < FFTConstants::kNumBands; ++b) {
            const float bf = static_cast<float>(b);
            const float wave = 0.22f + 0.16f * std::sin(elapsedTimeSec * 2.6f - bf * 0.35f) +
                               0.10f * bassPulse * std::exp(-bf * 0.09f);
            spectrumUboData_.fftBands[b >> 2u][static_cast<int>(b & 3u)] =
                std::clamp(wave, 0.05f, 1.0f);
        }
        spectrumUboData_.audioStats = glm::vec4(
            bassPulse,
            bassPulse * 0.85f,
            0.28f + 0.16f * std::sin(elapsedTimeSec * 1.9f),
            0.22f + 0.12f * std::cos(elapsedTimeSec * 2.7f));
    }

    spectrumUboData_.mapState = glm::vec4(
        static_cast<float>(static_cast<uint8_t>(activeMapId_)),
        bpm,
        beatPhase,
        mapAsset.corridorSpanZ);

    glBindBuffer(GL_UNIFORM_BUFFER, spectrumUbo_);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(SpectrumUniformData), &spectrumUboData_);
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, spectrumUbo_);
}

void Renderer::renderScene(const VehicleController& vehicle,
                           const Camera& camera,
                           const TrackCurveState& trackCurve,
                           const RaceSession& session,
                           ParticleSystem& particles,
                           double audioTimeSec,
                           float alpha,
                           float elapsedTimeSec,
                           GraphicsTier tier) noexcept {
    if (!ready_ || eglDisplay_ == EGL_NO_DISPLAY ||
        eglSurface_ == EGL_NO_SURFACE || eglContext_ == EGL_NO_CONTEXT) {
        return;
    }

    setGraphicsTier(tier);
    particles.setGraphicsTier(tier);

    const RaceScoreState& score = session.state();
    const std::size_t mapIdx =
        std::min<std::size_t>(static_cast<std::size_t>(activeMapId_), Catalog::kMapCount - 1u);
    const std::size_t vehIdx =
        std::min<std::size_t>(static_cast<std::size_t>(activeVehicleId_), Catalog::kVehicleCount - 1u);
    const MapGpuAsset& mapAsset = mapAssets_[mapIdx];
    const VehicleGpuAsset& vehAsset = vehicleAssets_[vehIdx];

    const float aspect = static_cast<float>(width_) / static_cast<float>(std::max(1, height_));
    glm::vec3 camPos(0.0f);
    const glm::mat4 viewProj = camera.computeViewProj(aspect, alpha, camPos);
    glm::vec3 camRight(1.0f, 0.0f, 0.0f);
    glm::vec3 camUp(0.0f, 1.0f, 0.0f);
    camera.computeBasisVectors(alpha, camRight, camUp);

    const float carX =
        vehicle.prevPositionX() + (vehicle.positionX() - vehicle.prevPositionX()) * alpha;
    const float carRollDeg =
        vehicle.prevRollDeg() + (vehicle.rollDeg() - vehicle.prevRollDeg()) * alpha;
    const float carPitchDeg =
        vehicle.prevPitchDeg() + (vehicle.pitchDeg() - vehicle.prevPitchDeg()) * alpha;
    const float scrollZ =
        vehicle.prevDistanceTraveled() +
        (vehicle.distanceTraveled() - vehicle.prevDistanceTraveled()) * alpha;

    const float beatPhase = std::sin(elapsedTimeSec * 6.2831853f * (activeBpm_ / 60.0f));
    const float idlePulse = 0.28f + 0.50f * std::pow(0.5f + 0.5f * beatPhase, 3.0f);
    const float bassPulse = hasLiveAudioPulse_
                                ? std::clamp(0.16f + 0.94f * audioBassPulse_, 0.10f, 1.25f)
                                : idlePulse;

    const float invulnAlpha = score.isVehicleFlickerVisible() ? 1.0f : 0.25f;
    const PaletteColors palColors =
        Catalog::resolvePaletteColors(activePaletteId_, elapsedTimeSec, activeBpm_);

    uboData_.viewProj = viewProj;
    uboData_.trackParams = glm::vec4(0.0f, trackCurve.curveX, trackCurve.curveY, trackCurve.waveAmp);
    uboData_.timeParams = glm::vec4(trackCurve.wavePhase, scrollZ, elapsedTimeSec, bassPulse);
    uboData_.primaryColor = palColors.primary;
    uboData_.secondaryColor = palColors.secondary;
    uboData_.cameraPos = glm::vec4(camPos, aspect);
    uboData_.effectParams = glm::vec4(
        score.overdriveFactor,
        score.hitFlashFactor,
        invulnAlpha,
        trackCurve.smoothEnergy);

    glBindBuffer(GL_UNIFORM_BUFFER, sceneUbo_);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(SceneUniformData), &uboData_);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, sceneUbo_);

    updateSpectrumUbo(elapsedTimeSec, bassPulse, mapAsset);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    // -----------------------------------------------------------------------
    // Pass 1: MRT HDR Scene Pass (Attachment 0 = SceneColor, Attachment 1 = Emissive)
    // -----------------------------------------------------------------------
    postProcess_.beginScenePass();

    // 1a. Map-Aware Procedural Skybox
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    skyShader_.bind();
    skyQuadMesh_.draw();

    // 1b. Audio-Reactive Map Environment (Backdrop, Secondary Hero, Instanced Corridor Props)
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    if (mapAsset.shader.isValid()) {
        mapAsset.shader.bind();
        if (mapAsset.backdrop.isValid()) {
            mapAsset.shader.setDrawMode(0.0f);
            mapAsset.backdrop.draw();
        }
        if (mapAsset.secondary.isValid()) {
            mapAsset.shader.setDrawMode(1.0f);
            mapAsset.secondary.draw();
        }
        if (mapAsset.corridorPropCount > 0u) {
            mapAsset.shader.setDrawMode(2.0f);
            mapAsset.corridorProps.drawStatic(mapAsset.corridorPropCount);
        }
        if (mapAsset.corridorAuxPropCount > 0u) {
            mapAsset.shader.setDrawMode(3.0f);
            mapAsset.corridorAuxProps.drawStatic(mapAsset.corridorAuxPropCount);
        }
        glBindVertexArray(0);
    }

    // 1c. Curved 3-Lane Neon Highway (Opaque on Maps 1-4, Transparent Glass/Neon on Map 5)
    roadShader_.bind();
    if (mapAsset.roadTransparent) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        roadMesh_.draw();
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    } else {
        roadMesh_.draw();
    }

    // 1d. Beat Orbs & Obstacles (Instanced, anchored to audioTimeSec in 2.2s lookahead)
    const float scrollSpeed = vehicle.forwardSpeed();
    std::size_t orbInstCount = 0;
    const auto& orbs = session.orbs();
    const std::size_t orbEnd = session.activeOrbEnd();
    for (std::size_t i = session.activeOrbBegin();
         i < orbEnd && orbInstCount < kMaxEntityInstances;
         ++i) {
        const OrbEntity& orb = orbs[i];
        if (orb.resolved) {
            continue;
        }
        const float zWorld = RaceSession::computeWorldZ(orb.timeSec, audioTimeSec, scrollSpeed);
        if (zWorld < -220.0f || zWorld > 8.0f) {
            continue;
        }
        const float xWorld = VehicleController::laneToX(orb.lane);
        const float hoverY = 0.72f + 0.10f * std::sin(elapsedTimeSec * 4.5f + static_cast<float>(i));
        const float scale = (orb.strength == BeatStrength::Drop)
                                ? 1.18f
                                : ((orb.strength == BeatStrength::Strong) ? 1.06f : 0.94f);

        glm::vec4 tint(palColors.secondary.r, palColors.secondary.g, palColors.secondary.b, 1.35f);
        if (orb.strength == BeatStrength::Drop) {
            tint = glm::vec4(1.0f, 0.84f, 0.14f, 1.65f);
        } else if (orb.strength == BeatStrength::Strong) {
            tint = glm::vec4(palColors.primary.r, palColors.primary.g, palColors.primary.b, 1.50f);
        }
        if (score.isOverdrive) {
            tint = glm::mix(tint, glm::vec4(1.0f, 0.95f, 0.55f, 1.75f), 0.35f * score.overdriveFactor);
        }

        orbInstanceStaging_[orbInstCount++] = EntityInstanceData{
            glm::vec4(xWorld, hoverY, zWorld, scale),
            tint,
            glm::vec4(elapsedTimeSec * 3.1f + static_cast<float>(i) * 0.6f, 0.0f, bassPulse, 0.0f),
        };
    }

    std::size_t obsInstCount = 0;
    const auto& obstacles = session.obstacles();
    const std::size_t obsEnd = session.activeObstacleEnd();
    for (std::size_t i = session.activeObstacleBegin();
         i < obsEnd && obsInstCount < kMaxEntityInstances;
         ++i) {
        const ObstacleEntity& obs = obstacles[i];
        if (obs.hitByPlayer) {
            continue;
        }
        const float zWorld = RaceSession::computeWorldZ(obs.timeSec, audioTimeSec, scrollSpeed);
        if (zWorld < -220.0f || zWorld > 10.0f) {
            continue;
        }
        const float xWorld = VehicleController::laneToX(obs.lane);
        obstacleInstanceStaging_[obsInstCount++] = EntityInstanceData{
            glm::vec4(xWorld, 0.0f, zWorld, 1.0f),
            glm::vec4(1.0f, 0.18f, 0.05f, 1.65f),
            glm::vec4(0.0f, 1.0f, bassPulse, 0.0f),
        };
    }

    if (orbInstCount > 0 || obsInstCount > 0) {
        entityShader_.bind();
        if (orbInstCount > 0) {
            orbInstancedMesh_.drawInstanced(orbInstanceStaging_.data(), orbInstCount);
        }
        if (obsInstCount > 0) {
            obstacleInstancedMesh_.drawInstanced(obstacleInstanceStaging_.data(), obsInstCount);
        }
        glBindVertexArray(0);
    }

    // 1e. Active Player Vehicle + Wheels / Hover Plasma Rings + Active Overdrive Split Wing
    if (score.isVehicleFlickerVisible()) {
        const VehicleVisualColors defaultColors = Catalog::defaultVehicleColors(activeVehicleId_);
        const VehicleVisualColors vColors =
            useCustomVehicleColors_
                ? VehicleVisualColors{
                      .body = glm::vec4(glm::clamp(glm::vec3(customVehicleColors_.body), 0.0f, 1.0f), 1.0f),
                      .trim = glm::vec4(glm::clamp(glm::vec3(customVehicleColors_.trim), 0.0f, 1.0f), 1.0f),
                      .rim = glm::vec4(glm::clamp(glm::vec3(customVehicleColors_.rim), 0.0f, 1.0f), 1.0f),
                      .trail = glm::vec4(glm::clamp(glm::vec3(customVehicleColors_.trail), 0.0f, 1.0f), 1.0f),
                  }
                : defaultColors;
        const float hoverBob = vehAsset.isHoverbike
                                   ? (0.045f * std::sin(elapsedTimeSec * 4.8f))
                                   : 0.0f;

        glm::mat4 carBase(1.0f);
        carBase = glm::translate(carBase, glm::vec3(carX, 0.02f + hoverBob, 0.0f));
        carBase = glm::rotate(carBase, glm::radians(carRollDeg), glm::vec3(0.0f, 0.0f, 1.0f));
        carBase = glm::rotate(carBase, glm::radians(carPitchDeg), glm::vec3(1.0f, 0.0f, 0.0f));

        const float paletteBlend =
            useCustomVehicleColors_
                ? (Catalog::palette(activePaletteId_).isPrismatic ? 0.30f : 0.14f)
                : 0.78f;
        const glm::vec4 trimBase = glm::mix(vColors.trim, palColors.primary, paletteBlend);
        const glm::vec4 rimBase = glm::mix(vColors.rim, palColors.secondary, paletteBlend);
        const glm::vec4 trimCol = glm::mix(
            trimBase,
            glm::vec4(1.0f, 0.88f, 0.30f, 1.0f),
            score.overdriveFactor * 0.45f);

        vehicleShader_.bind();
        vehicleShader_.setBodyColor(vColors.body);
        vehicleShader_.setTrimColor(trimCol);
        vehicleShader_.setModelMatrix(carBase);
        vehAsset.chassis.draw();

        // Active split rear wing (Hyperion GT) elevates and pitches during Overdrive
        if (vehAsset.activeWing.isValid()) {
            const float od = vehicle.overdriveVisual();
            const glm::vec3 wingPos =
                vehAsset.activeWingRestOffset + vehAsset.activeWingOverdriveOffset * od;
            const float wingPitchRad =
                glm::radians(vehAsset.activeWingOverdrivePitchDeg * od);
            glm::mat4 wingMat = glm::translate(carBase, wingPos);
            wingMat = glm::rotate(wingMat, wingPitchRad, glm::vec3(1.0f, 0.0f, 0.0f));
            vehicleShader_.setBodyColor(vColors.body);
            vehicleShader_.setTrimColor(glm::mix(trimCol, palColors.secondary, 0.45f * od));
            vehicleShader_.setModelMatrix(wingMat);
            vehAsset.activeWing.draw();
        }

        // Wheels (4x spinning around X) or Pulse-X hovering plasma glow rings (2x hovering/Y-spinning)
        vehicleShader_.setBodyColor(glm::vec4(0.04f, 0.04f, 0.07f, 1.0f));
        vehicleShader_.setTrimColor(rimBase);
        const float spinAngle = -vehicle.wheelSpinRad();
        for (uint32_t w = 0; w < vehAsset.wheelCount; ++w) {
            glm::vec3 offset = vehAsset.wheelOffsets[w];
            glm::mat4 wheelMat(1.0f);
            if (vehAsset.isHoverbike) {
                const float ringFloat =
                    0.03f * std::sin(elapsedTimeSec * 7.2f + static_cast<float>(w) * 3.14159f);
                const float ringScale =
                    1.0f + 0.06f * bassPulse + 0.08f * score.overdriveFactor;
                offset.y += ringFloat;
                wheelMat = glm::translate(carBase, offset);
                wheelMat = glm::rotate(wheelMat,
                                       elapsedTimeSec * (w == 0u ? 4.2f : -4.2f),
                                       glm::vec3(0.0f, 1.0f, 0.0f));
                wheelMat = glm::scale(wheelMat, glm::vec3(ringScale, 1.0f, ringScale));
            } else {
                wheelMat = glm::translate(carBase, offset);
                wheelMat = glm::rotate(wheelMat, spinAngle, glm::vec3(1.0f, 0.0f, 0.0f));
            }
            vehicleShader_.setModelMatrix(wheelMat);
            vehAsset.wheel.draw();
        }
    }

    // 1f. Additive GPU-Instanced Particles (sparks, orb bursts, wheel light trails)
    particles.render(viewProj, camRight, camUp);

    // -----------------------------------------------------------------------
    // Pass 2 & 3: Quarter-Res Ping-Pong Gaussian Bloom + ACES Filmic Composite
    // -----------------------------------------------------------------------
    BloomConfig bloomCfg;
    bloomCfg.tier = tier;
    bloomCfg.bloomIntensity = (tier == GraphicsTier::Low) ? 0.72f : 0.85f;
    bloomCfg.overdriveFactor = score.overdriveFactor;
    bloomCfg.hitFlashFactor = score.hitFlashFactor;
    bloomCfg.chromaticAberrationMax = (tier == GraphicsTier::High) ? 0.004f : 0.0f;
    bloomCfg.elapsedTimeSec = elapsedTimeSec;
    bloomCfg.aspectRatio = aspect;
    postProcess_.executeBloomAndComposite(bloomCfg);
}

void Renderer::endFrame() noexcept {
    if (!ready_ || eglDisplay_ == EGL_NO_DISPLAY || eglSurface_ == EGL_NO_SURFACE) {
        return;
    }
    if (eglSwapBuffers(eglDisplay_, eglSurface_) == EGL_FALSE) {
        const EGLint err = eglGetError();
        if (err == EGL_CONTEXT_LOST || err == EGL_BAD_SURFACE) {
            __android_log_print(ANDROID_LOG_WARN, kLogTag,
                                "eglSwapBuffers failed (0x%x); marking renderer for reinit",
                                static_cast<unsigned int>(err));
            ready_ = false;
            contextLost_ = true;
        }
    }
}

}  // namespace neon
