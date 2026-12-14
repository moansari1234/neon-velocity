#include "render/Renderer.hpp"

#include "gameplay/VehicleController.hpp"
#include "render/Camera.hpp"
#include "render/ProceduralMeshBuilder.hpp"

#include <android/log.h>
#include <android/native_window.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace neon {

namespace {
constexpr const char* kLogTag = "NeonRenderer";
}  // namespace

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
        !vehicleShader_.loadFromAssets(assetManager, "shaders/vehicle.vert", "shaders/vehicle.frag")) {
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

    return true;
}

void Renderer::destroyGpuResources() noexcept {
    if (eglContext_ != EGL_NO_CONTEXT && eglDisplay_ != EGL_NO_DISPLAY) {
        skyQuadMesh_.destroy();
        roadMesh_.destroy();
        vehicleChassisMesh_.destroy();
        vehicleWheelMesh_.destroy();

        skyShader_.destroy();
        roadShader_.destroy();
        vehicleShader_.destroy();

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
    glViewport(0, 0, width_, height_);
    glClearColor(0.02f, 0.015f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::renderScene(const VehicleController& vehicle,
                           const Camera& camera,
                           float alpha,
                           float elapsedTimeSec) noexcept {
    if (!ready_) {
        return;
    }

    const float aspect = static_cast<float>(width_) / static_cast<float>(std::max(1, height_));
    glm::vec3 camPos(0.0f);
    const glm::mat4 viewProj = camera.computeViewProj(aspect, alpha, camPos);

    const float carX =
        vehicle.prevPositionX() + (vehicle.positionX() - vehicle.prevPositionX()) * alpha;
    const float carRollDeg =
        vehicle.prevRollDeg() + (vehicle.rollDeg() - vehicle.prevRollDeg()) * alpha;
    const float scrollZ =
        vehicle.prevDistanceTraveled() +
        (vehicle.distanceTraveled() - vehicle.prevDistanceTraveled()) * alpha;

    // Gentle synthwave horizon curvature (driven by live FFT bass pulse when audio plays)
    const float curveX = 0.48f * std::sin(elapsedTimeSec * 0.27f);
    const float curveY = 0.24f * std::sin(elapsedTimeSec * 0.19f + 0.6f) - 0.08f;
    const float waveAmp = 0.32f;
    const float trackPhase = elapsedTimeSec * 1.15f;
    const float beatPhase = std::sin(elapsedTimeSec * 6.2831853f * 2.0f);  // Fallback idle pulse
    const float idlePulse = 0.30f + 0.55f * std::pow(0.5f + 0.5f * beatPhase, 3.0f);
    const float bassPulse = hasLiveAudioPulse_
                                ? std::clamp(0.18f + 0.92f * audioBassPulse_, 0.10f, 1.15f)
                                : idlePulse;

    uboData_.viewProj = viewProj;
    uboData_.trackParams = glm::vec4(0.0f, curveX, curveY, waveAmp);
    uboData_.timeParams = glm::vec4(trackPhase, scrollZ, elapsedTimeSec, bassPulse);
    uboData_.primaryColor = glm::vec4(1.0f, 0.0f, 0.498f, 1.0f);    // Outrun Magenta #FF007F
    uboData_.secondaryColor = glm::vec4(0.0f, 0.941f, 1.0f, 1.0f);  // Electric Cyan #00F0FF
    uboData_.cameraPos = glm::vec4(camPos, aspect);

    glBindBuffer(GL_UNIFORM_BUFFER, sceneUbo_);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(SceneUniformData), &uboData_);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, sceneUbo_);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    // 1. Procedural Horizon Sky & Segmented Sun
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    skyShader_.bind();
    skyQuadMesh_.draw();

    // 2. Curved 3-Lane Neon Highway
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    roadShader_.bind();
    roadMesh_.draw();

    // 3. Vector-84 Starter Supercar + 4 Rotating Wheels
    glm::mat4 carBase(1.0f);
    carBase = glm::translate(carBase, glm::vec3(carX, 0.02f, 0.0f));
    carBase = glm::rotate(carBase, glm::radians(carRollDeg), glm::vec3(0.0f, 0.0f, 1.0f));
    carBase = glm::rotate(carBase, glm::radians(vehicle.pitchDeg()), glm::vec3(1.0f, 0.0f, 0.0f));

    vehicleShader_.bind();
    vehicleShader_.setBodyColor(glm::vec4(0.08f, 0.09f, 0.17f, 1.0f));
    vehicleShader_.setTrimColor(glm::vec4(1.0f, 0.05f, 0.48f, 1.0f));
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

void Renderer::endFrame() noexcept {
    if (!ready_) {
        return;
    }
    eglSwapBuffers(eglDisplay_, eglSurface_);
}

}  // namespace neon
