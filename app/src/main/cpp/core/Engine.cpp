#include "core/Engine.hpp"

#include "gameplay/RaceMode.hpp"

#include <android/configuration.h>
#include <android/log.h>
#include <android/native_window.h>
#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace neon {

namespace {
constexpr const char* kLogTag = "NeonEngine";

void handleAppCmdThunk(android_app* app, int32_t cmd) {
    auto* engine = static_cast<Engine*>(app->userData);
    if (engine) {
        engine->onAppCmd(app, cmd);
    }
}

bool motionEventFilter(const GameActivityMotionEvent* event) {
    if (!event) {
        return false;
    }
    const int32_t source = event->source;
    return (source & AINPUT_SOURCE_TOUCHSCREEN) == AINPUT_SOURCE_TOUCHSCREEN ||
           (source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK ||
           (source & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD;
}
}  // namespace

Engine::~Engine() {
    stopAudioWorker();
    audioEngine_.shutdown();
    fftProcessor_.shutdown();
    uiManager_.shutdown();
    renderer_.shutdown();
    bridge_.shutdown();
}

void Engine::run(android_app* app) {
    if (!app) {
        return;
    }

    app->userData = this;
    app->onAppCmd = handleAppCmdThunk;
    android_app_set_motion_event_filter(app, motionEventFilter);

    bridge_.initialize(app->activity->vm,
                       app->activity->javaGameActivity,
                       app->activity->assetManager,
                       app->activity->internalDataPath);

    fftProcessor_.init(AudioEngine::kSampleRateHz);
    if (!audioEngine_.init()) {
        __android_log_print(ANDROID_LOG_WARN, kLogTag, "AudioEngine Oboe init failed");
    }
    audioEngine_.setLooping(true);
    startAudioWorker();

    vehicle_.reset(1);
    camera_.reset();
    clock_.resetTick();
    fpsWindowStartSec_ = clock_.elapsedSec();

    while (running_) {
        int events = 0;
        android_poll_source* source = nullptr;
        const bool shouldAnimate = hasWindow_ && isResumed_;
        const int timeoutMs = shouldAnimate ? 0 : -1;

        while (ALooper_pollOnce(timeoutMs, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) {
                source->process(app, source);
            }
            if (app->destroyRequested != 0) {
                running_ = false;
                break;
            }
            // If we became active mid-poll, switch subsequent polls to non-blocking.
            if (hasWindow_ && isResumed_) {
                break;
            }
        }

        if (!running_) {
            break;
        }

        if (hasWindow_ && isResumed_ && renderer_.isReady()) {
            tickAndRender(app);
        }
    }

    stopAudioWorker();
    audioEngine_.shutdown();
    fftProcessor_.shutdown();
    uiManager_.shutdown();
    renderer_.shutdown();
    bridge_.shutdown();
}

void Engine::onAppCmd(android_app* app, int32_t cmd) {
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            if (app->window != nullptr) {
                hasWindow_ = true;
                updateWindowMetrics(app);
                if (renderer_.init(app->window, bridge_.assetManager())) {
                    uiManager_.init(renderer_.width(), renderer_.height(),
                                    renderer_.densityScale());
                } else {
                    __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Renderer init failed");
                }
                clock_.resetTick();
            }
            break;

        case APP_CMD_TERM_WINDOW:
            hasWindow_ = false;
            uiManager_.shutdown();
            renderer_.shutdown();
            break;

        case APP_CMD_WINDOW_RESIZED:
        case APP_CMD_CONFIG_CHANGED:
            if (hasWindow_ && app->window != nullptr) {
                updateWindowMetrics(app);
                renderer_.resize(ANativeWindow_getWidth(app->window),
                                 ANativeWindow_getHeight(app->window));
                uiManager_.setViewport(renderer_.width(), renderer_.height(),
                                       renderer_.densityScale());
            }
            break;

        case APP_CMD_RESUME:
            isResumed_ = true;
            clock_.resetTick();
            accumulatorSec_ = 0.0;
            audioEngine_.resumeStream();
            if (!userPaused_.load(std::memory_order_acquire) &&
                !trackLoading_.load(std::memory_order_acquire)) {
                audioEngine_.play();
            }
            break;

        case APP_CMD_PAUSE:
            isResumed_ = false;
            audioEngine_.pause();
            audioEngine_.suspendStream();
            break;

        case APP_CMD_GAINED_FOCUS:
            hasFocus_ = true;
            clock_.resetTick();
            break;

        case APP_CMD_LOST_FOCUS:
            hasFocus_ = false;
            break;

        case APP_CMD_DESTROY:
            audioEngine_.pause();
            running_ = false;
            break;

        default:
            break;
    }
}

void Engine::updateWindowMetrics(android_app* app) {
    if (!app || !app->window) {
        return;
    }
    const int32_t w = ANativeWindow_getWidth(app->window);
    const int32_t h = ANativeWindow_getHeight(app->window);
    float densityScale = 2.0f;
    if (app->config != nullptr) {
        const int32_t densityDpi = AConfiguration_getDensity(app->config);
        if (densityDpi > 0 && densityDpi != ACONFIGURATION_DENSITY_ANY &&
            densityDpi != ACONFIGURATION_DENSITY_NONE) {
            densityScale = static_cast<float>(densityDpi) / 160.0f;
        }
    }
    renderer_.setDensityScale(densityScale);
    input_.setViewport(w, h, densityScale);
}

void Engine::startAudioWorker() {
    std::lock_guard<std::mutex> lock(workerMutex_);
    if (audioWorkerThread_.joinable()) {
        return;
    }
    workerStop_ = false;
    requestedTrackIdx_ = 0;
    hasPendingTrackRequest_ = true;
    audioWorkerThread_ = std::thread(&Engine::audioWorkerLoop, this);
}

void Engine::stopAudioWorker() noexcept {
    {
        std::lock_guard<std::mutex> lock(workerMutex_);
        workerStop_ = true;
        workerCv_.notify_all();
    }
    if (audioWorkerThread_.joinable()) {
        audioWorkerThread_.join();
    }
}

void Engine::requestTrackIndex(int32_t index) noexcept {
    const int32_t wrapped =
        ((index % static_cast<int32_t>(SynthTrackGenerator::kTrackCount)) +
         static_cast<int32_t>(SynthTrackGenerator::kTrackCount)) %
        static_cast<int32_t>(SynthTrackGenerator::kTrackCount);
    {
        std::lock_guard<std::mutex> lock(workerMutex_);
        requestedTrackIdx_ = wrapped;
        hasPendingTrackRequest_ = true;
        trackLoading_.store(true, std::memory_order_release);
    }
    workerCv_.notify_one();
}

void Engine::audioWorkerLoop() {
    const std::string baseDataDir = bridge_.internalDataPath();
    const std::string cacheDir = baseDataDir.empty() ? std::string{} : (baseDataDir + "/cache");
    std::size_t preCacheNextIdx = 1u;
    bool preCacheComplete = cacheDir.empty();

    while (true) {
        int32_t targetTrack = -1;
        {
            std::unique_lock<std::mutex> lock(workerMutex_);
            if (!hasPendingTrackRequest_ && preCacheComplete && !workerStop_) {
                workerCv_.wait(lock, [&]() {
                    return workerStop_ || hasPendingTrackRequest_;
                });
            }
            if (workerStop_) {
                break;
            }
            if (hasPendingTrackRequest_) {
                targetTrack = requestedTrackIdx_;
                hasPendingTrackRequest_ = false;
            }
        }

        if (targetTrack >= 0) {
            const SynthTrackId trackId =
                SynthTrackGenerator::trackIdFromIndex(static_cast<std::size_t>(targetTrack));
            const SynthTrackDescriptor desc = synthGen_.getDescriptor(trackId);

            DecodedAudio decoded;
            bool loadedFromWav = false;
            if (!cacheDir.empty()) {
                std::string wavPath;
                if (synthGen_.ensureCachedWav(trackId, cacheDir, wavPath)) {
                    loadedFromWav = audioDecoder_.decodeFile(wavPath, decoded);
                }
            }

            if (!loadedFromWav) {
                std::vector<float> pcm;
                if (synthGen_.synthesizeTrackToPcm(trackId, pcm, AudioEngine::kSampleRateHz)) {
                    decoded.stereoInterleaved = std::move(pcm);
                    decoded.sampleRateHz = AudioEngine::kSampleRateHz;
                    const std::size_t frames = decoded.stereoInterleaved.size() / 2u;
                    decoded.monoSamples.resize(frames);
                    for (std::size_t i = 0; i < frames; ++i) {
                        decoded.monoSamples[i] = 0.5f * (decoded.stereoInterleaved[i * 2u] +
                                                         decoded.stereoInterleaved[i * 2u + 1u]);
                    }
                    decoded.durationSec =
                        static_cast<double>(frames) / static_cast<double>(AudioEngine::kSampleRateHz);
                }
            }

            if (!decoded.stereoInterleaved.empty()) {
                TrackMetadata meta;
                meta.idHash = desc.idHash;
                meta.title = desc.title;
                meta.artist = "Neon Velocity Synth";
                meta.bpm = desc.bpm;
                meta.durationSec = decoded.durationSec;
                meta.isBuiltIn = true;

                const BeatMap beatMap = beatAnalyzer_.analyzeOrLoadCached(
                    decoded.monoSamples.data(),
                    decoded.monoSamples.size(),
                    meta,
                    RaceModeId::Standard,
                    cacheDir);

                const std::size_t frames = decoded.stereoInterleaved.size() / 2u;
                if (audioEngine_.loadTrackPcm(decoded.stereoInterleaved.data(),
                                              frames,
                                              decoded.sampleRateHz)) {
                    activeTrackIdx_.store(targetTrack, std::memory_order_release);
                    activeTrackBpm_.store(beatMap.metadata.bpm, std::memory_order_release);
                    activeBeatCount_.store(beatMap.beats.size(), std::memory_order_release);
                    activeObstacleCount_.store(beatMap.obstacles.size(), std::memory_order_release);
                    if (!userPaused_.load(std::memory_order_acquire)) {
                        audioEngine_.play();
                    }
                    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                                        "Loaded track '%s': %.1f BPM, %zu beats, %zu obstacles",
                                        desc.title,
                                        beatMap.metadata.bpm,
                                        beatMap.beats.size(),
                                        beatMap.obstacles.size());
                }
            }
            trackLoading_.store(false, std::memory_order_release);
            continue;
        }

        // Background pre-cache remaining built-in synthwave WAV tracks
        if (!preCacheComplete) {
            if (preCacheNextIdx < SynthTrackGenerator::kTrackCount) {
                const SynthTrackId id = SynthTrackGenerator::trackIdFromIndex(preCacheNextIdx);
                std::string wavPath;
                synthGen_.ensureCachedWav(id, cacheDir, wavPath);
                ++preCacheNextIdx;
            } else {
                preCacheComplete = true;
            }
        }
    }
}

void Engine::updateLiveSpectrum(float dtSec) noexcept {
    std::size_t totalNew = 0u;
    while (true) {
        const std::size_t popped =
            audioEngine_.popLiveMonoSamples(livePopScratch_.data(), livePopScratch_.size());
        if (popped == 0u) {
            break;
        }
        const std::size_t winSize = liveFftWindow_.size();
        if (popped >= winSize) {
            std::memcpy(liveFftWindow_.data(),
                        livePopScratch_.data() + (popped - winSize),
                        winSize * sizeof(float));
        } else {
            const std::size_t keep = winSize - popped;
            std::memmove(liveFftWindow_.data(),
                         liveFftWindow_.data() + popped,
                         keep * sizeof(float));
            std::memcpy(liveFftWindow_.data() + keep,
                        livePopScratch_.data(),
                        popped * sizeof(float));
        }
        totalNew += popped;
    }

    if (totalNew > 0u) {
        fftProcessor_.processFrame(liveFftWindow_.data(), liveSpectrum_);
        const float targetBass =
            std::clamp(liveSpectrum_.subBass * 0.65f + liveSpectrum_.bass * 0.45f, 0.0f, 1.0f);
        const float targetEnergy = std::clamp(liveSpectrum_.rmsEnergy * 2.4f, 0.10f, 1.0f);
        const float rise = 1.0f - std::exp(-dtSec * 24.0f);
        const float fall = 1.0f - std::exp(-dtSec * 10.0f);
        liveBassPulse_ += (targetBass - liveBassPulse_) * ((targetBass > liveBassPulse_) ? rise : fall);
        liveSmoothEnergy_ += (targetEnergy - liveSmoothEnergy_) * fall;
    } else if (!audioEngine_.isPlaying()) {
        const float decay = std::exp(-dtSec * 8.0f);
        liveBassPulse_ *= decay;
        liveSmoothEnergy_ = 0.20f + (liveSmoothEnergy_ - 0.20f) * decay;
        for (float& band : liveSpectrum_.bands) {
            band *= decay;
        }
    }
}

void Engine::tickAndRender(android_app* app) {
    const double frameStartSec = clock_.elapsedSec();
    const double dtSec = clock_.tick();
    accumulatorSec_ = std::min(accumulatorSec_ + dtSec,
                               static_cast<double>(kFixedDt) * kMaxSubstepsPerFrame);

    audioEngine_.maintainStream();
    updateLiveSpectrum(static_cast<float>(dtSec));

    // Poll GameActivity input buffers once per rendered frame
    const InputActions actions = input_.poll(app, &uiManager_);
    if (actions.resetPressed) {
        vehicle_.reset(1);
        camera_.reset();
        audioEngine_.triggerSfx(SfxType::OverdriveActivate);
    }
    bool laneChanged = false;
    if (actions.directLane >= 0) {
        laneChanged = vehicle_.setTargetLane(actions.directLane);
    } else if (actions.laneDelta != 0) {
        laneChanged = vehicle_.shiftLane(actions.laneDelta);
    }
    if (laneChanged) {
        bridge_.triggerHapticFeedback(48);
        audioEngine_.triggerSfx(SfxType::LaneSwitch);
    }

    // Fixed-step 120 Hz physics simulation
    const double simStartSec = clock_.elapsedSec();
    const RaceModeConfig mode = getRaceModeConfig(RaceModeId::Standard);
    int32_t substeps = 0;
    while (accumulatorSec_ >= static_cast<double>(kFixedDt) && substeps < kMaxSubstepsPerFrame) {
        vehicle_.step(kFixedDt, mode.speedMultiplier, liveSmoothEnergy_, 0.0f);
        camera_.step(kFixedDt, vehicle_.positionX(), vehicle_.rollDeg(), 62.0f);
        accumulatorSec_ -= static_cast<double>(kFixedDt);
        ++substeps;
    }
    const float alpha = static_cast<float>(accumulatorSec_ / static_cast<double>(kFixedDt));
    const double simEndSec = clock_.elapsedSec();

    // Render curved glowing road + Vector-84 + ImGui FPS/control & Phase 2 audio overlay
    const double renderStartSec = simEndSec;
    const float elapsedTimeSec = static_cast<float>(frameStartSec);

    renderer_.setAudioReactivePulse(liveBassPulse_, audioEngine_.isPlaying());
    renderer_.beginFrame();
    renderer_.renderScene(vehicle_, camera_, alpha, elapsedTimeSec);

    const int32_t currIdx = activeTrackIdx_.load(std::memory_order_acquire);
    const SynthTrackDescriptor currDesc = synthGen_.getDescriptor(
        SynthTrackGenerator::trackIdFromIndex(static_cast<std::size_t>(currIdx)));

    AudioOverlayState audioState;
    audioState.trackTitle = currDesc.title;
    audioState.musicalKey = currDesc.musicalKey;
    audioState.detectedBpm = activeTrackBpm_.load(std::memory_order_acquire);
    audioState.playbackTimeSec = clock_.syncedAudioTime(audioEngine_.getPlaybackTimeSec());
    audioState.durationSec = audioEngine_.getTrackDurationSec();
    audioState.beatCount = activeBeatCount_.load(std::memory_order_acquire);
    audioState.obstacleCount = activeObstacleCount_.load(std::memory_order_acquire);
    audioState.isPlaying = audioEngine_.isPlaying();
    audioState.isLoading = trackLoading_.load(std::memory_order_acquire);
    audioState.spectrum = &liveSpectrum_;

    AudioOverlayActions audioActions{};
    uiManager_.beginFrame(static_cast<float>(dtSec));
    uiManager_.renderPhase1Overlay(timingStats_, vehicle_, input_);
    uiManager_.renderPhase2AudioOverlay(audioState, audioActions);
    uiManager_.endFrame();

    if (audioActions.trackStepDelta != 0) {
        requestTrackIndex(currIdx + audioActions.trackStepDelta);
    }
    if (audioActions.togglePlayPause) {
        if (audioEngine_.isPlaying()) {
            userPaused_.store(true, std::memory_order_release);
            audioEngine_.pause();
        } else {
            userPaused_.store(false, std::memory_order_release);
            audioEngine_.play();
        }
    }
    if (audioActions.seekRequested) {
        audioEngine_.seekSec(audioActions.seekTargetSec);
    }
    if (audioActions.triggerOrbSfx) {
        audioEngine_.triggerSfx(SfxType::OrbPerfect);
    }
    if (audioActions.triggerCrashSfx) {
        audioEngine_.triggerSfx(SfxType::Crash);
        bridge_.triggerHapticFeedback(140);
    }

    renderer_.endFrame();
    const double frameEndSec = clock_.elapsedSec();

    // Update FPS & frame timing stats every 0.25s (zero heap allocation)
    ++fpsFrameCount_;
    const double fpsElapsed = frameEndSec - fpsWindowStartSec_;
    if (fpsElapsed >= 0.25) {
        timingStats_.fps = static_cast<float>(static_cast<double>(fpsFrameCount_) / fpsElapsed);
        timingStats_.frameTimeMs = static_cast<float>((fpsElapsed / fpsFrameCount_) * 1000.0);
        timingStats_.simTimeMs = static_cast<float>((simEndSec - simStartSec) * 1000.0);
        timingStats_.renderTimeMs = static_cast<float>((frameEndSec - renderStartSec) * 1000.0);
        fpsFrameCount_ = 0;
        fpsWindowStartSec_ = frameEndSec;
    }
}

}  // namespace neon

extern "C" void android_main(struct android_app* state) {
    neon::Engine engine;
    engine.run(state);
}
