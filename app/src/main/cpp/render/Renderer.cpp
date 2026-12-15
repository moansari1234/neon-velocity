#include "render/Renderer.hpp"

#include "gameplay/RaceSession.hpp"
#include "gameplay/VehicleController.hpp"
#include "render/Camera.hpp"
#include "render/ParticleSystem.hpp"
#include "render/ProceduralMeshBuilder.hpp"

#include <android/log.h>
#include <android/native_window.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace neon {

namespace {
constexpr const char* kLogTag = "NeonRenderer";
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

    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(maxInstances * sizeof(EntityInstanceData)),
                 nullptr,
                 GL_DYNAMIC_DRAW);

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

Renderer::~Renderer() {
    shutdown();
}

bool Renderer::init(ANativeWindow* window, AAssetManager* assetManager) {
    shutdown();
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
    width_ = std::max(1, static_cast<int32_t>(w));
    height_ = std::max(1, static_cast<int32_t>(h));

    if (!createGpuResources(assetManager)) {
        destroyEgl();
        return false;
    }

    glViewport(0, 0, width_, height_);
    ready_ = true;
    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                        "Renderer initialized: %dx%d (GL: %s)",
                        width_, height_,
                        reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    return true;
}

void Renderer::resize(int32_t width, int32_t height) {
    if (!ready_) {
        return;
    }
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    postProcess_.resize(width_, height_);
    glViewport(0, 0, width_, height_);
}

void Renderer::shutdown() noexcept {
    ready_ = false;
    destroyGpuResources();
    destroyEgl();
}

bool Renderer::initEgl(ANativeWindow* window) {
    eglDisplay_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (eglDisplay_ == EGL_NO_DISPLAY) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "eglGetDisplay failed");
        return false;
    }

    EGLint major = 0;
    EGLint minor = 0;
    if (!eglInitialize(eglDisplay_, &major, &minor)) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "eglInitialize failed");
        eglDisplay_ = EGL_NO_DISPLAY;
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
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    if (!skyQuadMesh_.upload(ProceduralMeshBuilder::buildFullscreenQuad())) {
        return false;
    }
    if (!roadMesh_.upload(ProceduralMeshBuilder::buildRoadRibbon())) {
        return false;
    }

    const VehicleMeshes vector84 = ProceduralMeshBuilder::buildVector84();
    if (!vehicleChassisMesh_.upload(vector84.chassis) ||
        !vehicleWheelMesh_.upload(vector84.wheel)) {
        return false;
    }
    wheelOffsets_ = vector84.wheelOffsets;

    if (!orbInstancedMesh_.upload(ProceduralMeshBuilder::buildBeatOrb(), kMaxEntityInstances) ||
        !obstacleInstancedMesh_.upload(ProceduralMeshBuilder::buildObstacleBarrier(),
                                       kMaxEntityInstances)) {
        return false;
    }

    if (!postProcess_.init(width_, height_, GraphicsTier::High, assetManager)) {
        return false;
    }

    return true;
}

void Renderer::destroyGpuResources() noexcept {
    if (eglContext_ != EGL_NO_CONTEXT && eglDisplay_ != EGL_NO_DISPLAY) {
        postProcess_.shutdown();
        orbInstancedMesh_.destroy();
        obstacleInstancedMesh_.destroy();

        skyQuadMesh_.destroy();
        roadMesh_.destroy();
        vehicleChassisMesh_.destroy();
        vehicleWheelMesh_.destroy();

        skyShader_.destroy();
        roadShader_.destroy();
        vehicleShader_.destroy();
        entityShader_.destroy();

        if (sceneUbo_ != 0) {
            glDeleteBuffers(1, &sceneUbo_);
            sceneUbo_ = 0;
        }
    }
}

void Renderer::beginFrame() noexcept {
    if (!ready_) {
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);
    glClearColor(0.02f, 0.015f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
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
    if (!ready_) {
        return;
    }

    const RaceScoreState& score = session.state();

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

    const float beatPhase = std::sin(elapsedTimeSec * 6.2831853f * 2.0f);
    const float idlePulse = 0.28f + 0.50f * std::pow(0.5f + 0.5f * beatPhase, 3.0f);
    const float bassPulse = hasLiveAudioPulse_
                                ? std::clamp(0.16f + 0.94f * audioBassPulse_, 0.10f, 1.25f)
                                : idlePulse;

    const float invulnAlpha = score.isVehicleFlickerVisible() ? 1.0f : 0.25f;

    uboData_.viewProj = viewProj;
    uboData_.trackParams = glm::vec4(0.0f, trackCurve.curveX, trackCurve.curveY, trackCurve.waveAmp);
    uboData_.timeParams = glm::vec4(trackCurve.wavePhase, scrollZ, elapsedTimeSec, bassPulse);
    uboData_.primaryColor = glm::vec4(1.0f, 0.0f, 0.498f, 1.0f);    // Outrun Magenta #FF007F
    uboData_.secondaryColor = glm::vec4(0.0f, 0.941f, 1.0f, 1.0f);  // Electric Cyan #00F0FF
    uboData_.cameraPos = glm::vec4(camPos, aspect);
    uboData_.effectParams = glm::vec4(
        score.overdriveFactor,
        score.hitFlashFactor,
        invulnAlpha,
        trackCurve.smoothEnergy);

    glBindBuffer(GL_UNIFORM_BUFFER, sceneUbo_);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(SceneUniformData), &uboData_);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, sceneUbo_);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    // -----------------------------------------------------------------------
    // Pass 1: MRT HDR Scene Pass (Attachment 0 = SceneColor, Attachment 1 = Emissive)
    // -----------------------------------------------------------------------
    postProcess_.beginScenePass();

    // 1a. Procedural Horizon Sky & Segmented Sun
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    skyShader_.bind();
    skyQuadMesh_.draw();

    // 1b. Curved 3-Lane Neon Highway
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    roadShader_.bind();
    roadMesh_.draw();

    // 1c. Beat Orbs & Obstacles (Instanced, anchored to audioTimeSec in 2.2s lookahead)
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

        glm::vec4 tint(0.0f, 0.941f, 1.0f, 1.35f);  // Cyan Normal
        if (orb.strength == BeatStrength::Drop) {
            tint = glm::vec4(1.0f, 0.82f, 0.12f, 1.65f);  // Solar Gold Drop
        } else if (orb.strength == BeatStrength::Strong) {
            tint = glm::vec4(1.0f, 0.08f, 0.56f, 1.50f);  // Hot Magenta Strong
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

    // 1d. Vector-84 Player Vehicle + 4 Rotating Wheels (with 1.0s post-hit flicker)
    if (score.isVehicleFlickerVisible()) {
        glm::mat4 carBase(1.0f);
        carBase = glm::translate(carBase, glm::vec3(carX, 0.02f, 0.0f));
        carBase = glm::rotate(carBase, glm::radians(carRollDeg), glm::vec3(0.0f, 0.0f, 1.0f));
        carBase = glm::rotate(carBase, glm::radians(carPitchDeg), glm::vec3(1.0f, 0.0f, 0.0f));

        vehicleShader_.bind();
        vehicleShader_.setBodyColor(glm::vec4(0.08f, 0.09f, 0.17f, 1.0f));
        const glm::vec4 trimCol = glm::mix(
            glm::vec4(1.0f, 0.05f, 0.48f, 1.0f),
            glm::vec4(1.0f, 0.88f, 0.30f, 1.0f),
            score.overdriveFactor * 0.45f);
        vehicleShader_.setTrimColor(trimCol);
        vehicleShader_.setModelMatrix(carBase);
        vehicleChassisMesh_.draw();

        vehicleShader_.setBodyColor(glm::vec4(0.04f, 0.04f, 0.07f, 1.0f));
        vehicleShader_.setTrimColor(glm::vec4(0.0f, 0.94f, 1.0f, 1.0f));
        const float spinAngle = -vehicle.wheelSpinRad();
        for (const glm::vec3& offset : wheelOffsets_) {
            glm::mat4 wheelMat = glm::translate(carBase, offset);
            wheelMat = glm::rotate(wheelMat, spinAngle, glm::vec3(1.0f, 0.0f, 0.0f));
            vehicleShader_.setModelMatrix(wheelMat);
            vehicleWheelMesh_.draw();
        }
    }

    // 1e. Additive GPU-Instanced Particles (sparks, orb bursts, wheel light trails)
    particles.render(viewProj, camRight, camUp);

    // -----------------------------------------------------------------------
    // Pass 2 & 3: Quarter-Res Ping-Pong Gaussian Bloom + ACES Filmic Composite
    // -----------------------------------------------------------------------
    BloomConfig bloomCfg;
    bloomCfg.tier = tier;
    bloomCfg.bloomIntensity = 0.85f;
    bloomCfg.overdriveFactor = score.overdriveFactor;
    bloomCfg.hitFlashFactor = score.hitFlashFactor;
    bloomCfg.chromaticAberrationMax = 0.004f;
    bloomCfg.elapsedTimeSec = elapsedTimeSec;
    bloomCfg.aspectRatio = aspect;
    postProcess_.executeBloomAndComposite(bloomCfg);
}

void Renderer::endFrame() noexcept {
    if (!ready_) {
        return;
    }
    eglSwapBuffers(eglDisplay_, eglSurface_);
}

}  // namespace neon
