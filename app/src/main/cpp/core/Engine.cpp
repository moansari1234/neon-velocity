#include "core/Engine.hpp"

#include <android/configuration.h>
#include <android/log.h>
#include <android/native_window.h>
#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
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
    particles_.shutdown();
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
    audioEngine_.setLooping(false);
    startAudioWorker();

    vehicle_.reset(1);
    vehicle_.setHoverbikeMode(Catalog::vehicle(activeVehicleId_).isHoverbike);
    trackGen_.reset();
    camera_.reset();
    particles_.init();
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
    particles_.shutdown();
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
                    if (!particles_.initGpu(bridge_.assetManager())) {
                        __android_log_print(ANDROID_LOG_WARN, kLogTag, "ParticleSystem GPU init failed");
                    }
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
            particles_.shutdown();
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
                !trackLoading_.load(std::memory_order_acquire) &&
                !raceSession_.state().isFailed &&
                !raceSession_.state().isFinished) {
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
    requestedRaceMode_ = RaceModeId::Standard;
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

void Engine::requestTrackAndMode(int32_t index, RaceModeId mode) noexcept {
    const int32_t wrapped =
        ((index % static_cast<int32_t>(SynthTrackGenerator::kTrackCount)) +
         static_cast<int32_t>(SynthTrackGenerator::kTrackCount)) %
        static_cast<int32_t>(SynthTrackGenerator::kTrackCount);
    {
        std::lock_guard<std::mutex> lock(workerMutex_);
        requestedTrackIdx_ = wrapped;
        requestedRaceMode_ = mode;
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
        RaceModeId targetMode = RaceModeId::Standard;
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
                targetMode = requestedRaceMode_;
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

                BeatMap beatMap = beatAnalyzer_.analyzeOrLoadCached(
                    decoded.monoSamples.data(),
                    decoded.monoSamples.size(),
                    meta,
                    targetMode,
                    cacheDir);

                const std::size_t frames = decoded.stereoInterleaved.size() / 2u;
                if (audioEngine_.loadTrackPcm(decoded.stereoInterleaved.data(),
                                              frames,
                                              decoded.sampleRateHz)) {
                    activeTrackIdx_.store(targetTrack, std::memory_order_release);
                    activeTrackBpm_.store(beatMap.metadata.bpm, std::memory_order_release);
                    activeBeatCount_.store(beatMap.beats.size(), std::memory_order_release);
                    activeObstacleCount_.store(beatMap.obstacles.size(), std::memory_order_release);

                    {
                        std::lock_guard<std::mutex> mapLock(pendingMapMutex_);
                        pendingBeatMap_ = std::move(beatMap);
                        pendingBeatMapMode_ = targetMode;
                        hasPendingBeatMap_.store(true, std::memory_order_release);
                    }

                    if (!userPaused_.load(std::memory_order_acquire)) {
                        audioEngine_.play();
                    }
                    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                                        "Loaded track '%s' (%s): %.1f BPM, %zu beats, %zu obstacles",
                                        desc.title,
                                        getRaceModeConfig(targetMode).name,
                                        desc.bpm,
                                        activeBeatCount_.load(std::memory_order_relaxed),
                                        activeObstacleCount_.load(std::memory_order_relaxed));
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

void Engine::restartCurrentRace(bool resetAudioClock) noexcept {
    raceSession_.start(activeBeatMap_, activeRaceMode_);
    vehicle_.reset(1);
    camera_.reset();
    camera_.setCinematicMode(activeRaceMode_ == RaceModeId::Cinematic);
    trackGen_.reset();
    trackGen_.setBpm(activeBeatMap_.metadata.bpm);
    particles_.clear();
    sectionCursor_ = 0;
    trailEmitAccumSec_ = 0.0f;
    postTrackTimerSec_ = 0.0;

    if (resetAudioClock) {
        userPaused_.store(false, std::memory_order_release);
        audioEngine_.seekSec(0.0);
        audioEngine_.play();
    }
}

SectionType Engine::sampleSectionAt(double timeSec) noexcept {
    const auto& secs = activeBeatMap_.sections;
    if (secs.empty()) {
        return SectionType::Build;
    }
    if (sectionCursor_ >= secs.size()) {
        sectionCursor_ = secs.size() - 1u;
    }
    while (sectionCursor_ > 0u && timeSec < secs[sectionCursor_].startSec) {
        --sectionCursor_;
    }
    while (sectionCursor_ + 1u < secs.size() && timeSec > secs[sectionCursor_].endSec) {
        ++sectionCursor_;
    }
    return secs[sectionCursor_].type;
}

float Engine::sampleBeatMapEnergyAt(double timeSec) const noexcept {
    const auto& curve = activeBeatMap_.energyCurve;
    if (curve.empty() || activeBeatMap_.energyCurveStepSec <= 0.0f) {
        return 0.35f;
    }
    const double idxF = std::clamp(
        timeSec / static_cast<double>(activeBeatMap_.energyCurveStepSec),
        0.0,
        static_cast<double>(curve.size() - 1u));
    const auto i0 = static_cast<std::size_t>(idxF);
    const std::size_t i1 = std::min(i0 + 1u, curve.size() - 1u);
    const float frac = static_cast<float>(idxF - static_cast<double>(i0));
    return curve[i0] * (1.0f - frac) + curve[i1] * frac;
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

    if (hasPendingBeatMap_.exchange(false, std::memory_order_acq_rel)) {
        {
            std::lock_guard<std::mutex> mapLock(pendingMapMutex_);
            activeBeatMap_ = std::move(pendingBeatMap_);
            activeRaceMode_ = pendingBeatMapMode_;
        }
        restartCurrentRace(false);
    }

    const bool loadingNow = trackLoading_.load(std::memory_order_acquire);
    const bool userPausedNow = userPaused_.load(std::memory_order_acquire);
    const RaceModeConfig modeCfg = getRaceModeConfig(activeRaceMode_);

    // Poll GameActivity input buffers once per rendered frame
    const InputActions actions = input_.poll(app, &uiManager_);
    if (actions.resetPressed && !loadingNow) {
        restartCurrentRace(true);
    }
    const bool raceActive = !loadingNow && !userPausedNow &&
                            !raceSession_.state().isFailed &&
                            !raceSession_.state().isFinished;
    if (raceActive && !modeCfg.isAutopilot) {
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
    }

    if (audioEngine_.isTrackFinished() && !loadingNow &&
        !raceSession_.state().isFailed && !raceSession_.state().isFinished) {
        postTrackTimerSec_ += dtSec;
    }

    const double rawAudioTime = clock_.syncedAudioTime(audioEngine_.getPlaybackTimeSec());
    const double raceAudioTime =
        audioEngine_.isTrackFinished()
            ? (activeBeatMap_.metadata.durationSec + postTrackTimerSec_)
            : rawAudioTime;

    // Fixed-step 120 Hz physics, beat sync, track curve, particles, and camera simulation
    const double simStartSec = clock_.elapsedSec();
    const SectionType currentSection = sampleSectionAt(raceAudioTime);
    const float mapEnergy = sampleBeatMapEnergyAt(raceAudioTime);
    const float combinedEnergy = audioEngine_.isPlaying()
                                     ? (0.55f * mapEnergy + 0.45f * liveSmoothEnergy_)
                                     : 0.20f;

    int32_t substeps = 0;
    while (accumulatorSec_ >= static_cast<double>(kFixedDt) && substeps < kMaxSubstepsPerFrame) {
        if (raceActive) {
            trackGen_.update(raceAudioTime, kFixedDt, combinedEnergy, currentSection);

            if (modeCfg.isAutopilot) {
                vehicle_.setTargetLane(raceSession_.autopilotTargetLane());
            }

            const float overdriveFactor = raceSession_.state().overdriveFactor;
            vehicle_.step(kFixedDt,
                          modeCfg.speedMultiplier,
                          trackGen_.curveState().smoothEnergy,
                          overdriveFactor);

            raceSession_.step(raceAudioTime, kFixedDt, vehicle_.targetLane());

            // Continuous light trails streaming behind rear tires (single central ribbon for Pulse-X hoverbike)
            trailEmitAccumSec_ += kFixedDt;
            if (trailEmitAccumSec_ >= 0.018f) {
                trailEmitAccumSec_ -= 0.018f;
                const float carX = vehicle_.positionX();
                const PaletteColors palCols = Catalog::resolvePaletteColors(
                    activePaletteId_, static_cast<float>(frameStartSec), activeTrackBpm_.load(std::memory_order_acquire));
                const glm::vec4 trailCol = glm::mix(
                    Catalog::defaultVehicleColors(activeVehicleId_).trail,
                    palCols.secondary,
                    0.70f);
                if (Catalog::vehicle(activeVehicleId_).isHoverbike) {
                    const glm::vec3 centerRear(carX, 0.24f, 1.66f);
                    particles_.emitWheelTrail(centerRear, centerRear, trailCol, overdriveFactor);
                } else {
                    const glm::vec3 leftRear(carX - 0.94f, 0.14f, 1.45f);
                    const glm::vec3 rightRear(carX + 0.94f, 0.14f, 1.45f);
                    particles_.emitWheelTrail(leftRear, rightRear, trailCol, overdriveFactor);
                }
            }

            particles_.step(kFixedDt, vehicle_.forwardSpeed());

            const float targetFov = Camera::computeTargetFov(
                trackGen_.curveState().smoothEnergy, overdriveFactor, modeCfg.speedMultiplier);
            camera_.step(kFixedDt, vehicle_.positionX(), vehicle_.rollDeg(), targetFov);
        } else {
            // Keep transient post-hit / pause / loading particle & camera shake decay smooth
            particles_.step(kFixedDt, 0.0f);
            raceSession_.step(raceAudioTime, kFixedDt, vehicle_.targetLane());
            camera_.step(kFixedDt, vehicle_.positionX(), vehicle_.rollDeg(), Camera::kBaseFovDeg);
        }

        accumulatorSec_ -= static_cast<double>(kFixedDt);
        ++substeps;
    }

    // Dispatch accumulated audio/haptic/particle events from fixed substeps
    const RaceFrameEvents events = raceSession_.consumeEvents();
    if (events.perfectCount > 0u) {
        audioEngine_.triggerSfx(SfxType::OrbPerfect);
        bridge_.triggerHapticFeedback(18);
    } else if (events.goodCount > 0u) {
        audioEngine_.triggerSfx(SfxType::OrbGood);
    }

    for (uint32_t i = 0; i < events.orbBurstCount; ++i) {
        const OrbBurstInfo& b = events.orbBursts[i];
        const glm::vec3 pos(VehicleController::laneToX(b.lane), 0.72f, -0.75f);
        const glm::vec4 col = (b.strength == BeatStrength::Drop)
                                  ? glm::vec4(1.0f, 0.85f, 0.15f, 1.0f)
                                  : ((b.strength == BeatStrength::Strong)
                                         ? glm::vec4(1.0f, 0.08f, 0.56f, 1.0f)
                                         : glm::vec4(0.0f, 0.941f, 1.0f, 1.0f));
        particles_.emitOrbBurst(pos, col, b.isPerfect);
    }

    if (events.overdriveActivated) {
        audioEngine_.triggerSfx(SfxType::OverdriveActivate);
        bridge_.triggerHapticFeedback(90);
        particles_.emitOrbBurst(glm::vec3(vehicle_.positionX(), 0.65f, 0.0f),
                                glm::vec4(1.0f, 0.88f, 0.22f, 1.2f),
                                true);
    }

    if (events.obstacleCollided) {
        audioEngine_.triggerSfx(SfxType::Crash);
        camera_.triggerShake(0.42f, 0.22f);
        bridge_.triggerHapticFeedback(145);
        particles_.emitSparks(glm::vec3(vehicle_.positionX(), 0.55f, -0.55f),
                              RaceSession::kCrashSparkCount,
                              glm::vec4(1.0f, 0.24f, 0.06f, 1.0f));
    }

    if (events.raceFailed || events.raceCompleted) {
        audioEngine_.pause();
    }

    const float alpha = static_cast<float>(accumulatorSec_ / static_cast<double>(kFixedDt));
    const double simEndSec = clock_.elapsedSec();

    // Render MRT HDR Scene + Bloom + ACES Composite + ImGui HUD
    const double renderStartSec = simEndSec;
    const float elapsedTimeSec = static_cast<float>(frameStartSec);

    renderer_.setActiveLoadout(activeVehicleId_, activeMapId_, activePaletteId_);
    renderer_.setAudioReactiveState(
        liveBassPulse_,
        audioEngine_.isPlaying(),
        &liveSpectrum_,
        activeTrackBpm_.load(std::memory_order_acquire));
    renderer_.beginFrame();
    renderer_.renderScene(vehicle_,
                          camera_,
                          trackGen_.curveState(),
                          raceSession_,
                          particles_,
                          raceAudioTime,
                          alpha,
                          elapsedTimeSec,
                          GraphicsTier::High);

    const int32_t currIdx = activeTrackIdx_.load(std::memory_order_acquire);
    const SynthTrackDescriptor currDesc = synthGen_.getDescriptor(
        SynthTrackGenerator::trackIdFromIndex(static_cast<std::size_t>(currIdx)));

    AudioOverlayState audioState;
    audioState.trackTitle = currDesc.title;
    audioState.musicalKey = currDesc.musicalKey;
    audioState.detectedBpm = activeTrackBpm_.load(std::memory_order_acquire);
    audioState.playbackTimeSec = rawAudioTime;
    audioState.durationSec = audioEngine_.getTrackDurationSec();
    audioState.beatCount = activeBeatCount_.load(std::memory_order_acquire);
    audioState.obstacleCount = activeObstacleCount_.load(std::memory_order_acquire);
    audioState.isPlaying = audioEngine_.isPlaying();
    audioState.isLoading = loadingNow;
    audioState.spectrum = &liveSpectrum_;

    RaceHudState hudState;
    hudState.score = &raceSession_.state();
    hudState.mode = activeRaceMode_;
    hudState.trackTitle = currDesc.title;
    hudState.isLoading = loadingNow;

    RosterOverlayState rosterState;
    rosterState.vehicleId = activeVehicleId_;
    rosterState.mapId = activeMapId_;
    rosterState.paletteId = activePaletteId_;

    AudioOverlayActions audioActions{};
    RaceHudActions hudActions{};
    RosterOverlayActions rosterActions{};
    uiManager_.beginFrame(static_cast<float>(dtSec));
    uiManager_.renderPhase1Overlay(
        timingStats_, vehicle_, input_, Catalog::vehicle(activeVehicleId_).displayName);
    uiManager_.renderPhase2AudioOverlay(audioState, audioActions);
    uiManager_.renderPhase3RaceHud(hudState, hudActions);
    uiManager_.renderPhase4RosterOverlay(rosterState, rosterActions);
    uiManager_.endFrame();

    if (rosterActions.vehicleDelta != 0) {
        constexpr int32_t kVehCount = static_cast<int32_t>(Catalog::kVehicleCount);
        const int32_t nextVeh =
            ((static_cast<int32_t>(activeVehicleId_) + rosterActions.vehicleDelta) % kVehCount + kVehCount) % kVehCount;
        activeVehicleId_ = static_cast<VehicleId>(nextVeh);
        vehicle_.setHoverbikeMode(Catalog::vehicle(activeVehicleId_).isHoverbike);
    }
    if (rosterActions.mapDelta != 0) {
        constexpr int32_t kMapCount = static_cast<int32_t>(Catalog::kMapCount);
        const int32_t nextMap =
            ((static_cast<int32_t>(activeMapId_) + rosterActions.mapDelta) % kMapCount + kMapCount) % kMapCount;
        activeMapId_ = static_cast<MapId>(nextMap);
    }
    if (rosterActions.paletteDelta != 0) {
        constexpr int32_t kPalCount = static_cast<int32_t>(Catalog::kPaletteCount);
        const int32_t nextPal =
            ((static_cast<int32_t>(activePaletteId_) + rosterActions.paletteDelta) % kPalCount + kPalCount) % kPalCount;
        activePaletteId_ = static_cast<PaletteId>(nextPal);
    }

    if (hudActions.modeChangeRequested) {
        userPaused_.store(false, std::memory_order_release);
        requestTrackAndMode(currIdx, hudActions.requestedMode);
    } else if (hudActions.nextTrackRequested || audioActions.trackStepDelta != 0) {
        const int32_t delta = hudActions.nextTrackRequested ? +1 : audioActions.trackStepDelta;
        userPaused_.store(false, std::memory_order_release);
        requestTrackAndMode(currIdx + delta, activeRaceMode_);
    } else if (hudActions.restartRequested) {
        restartCurrentRace(true);
    }

    if (audioActions.togglePlayPause) {
        if (audioEngine_.isPlaying()) {
            userPaused_.store(true, std::memory_order_release);
            audioEngine_.pause();
        } else if (!raceSession_.state().isFailed && !raceSession_.state().isFinished) {
            userPaused_.store(false, std::memory_order_release);
            audioEngine_.play();
        }
    }
    if (audioActions.seekRequested) {
        audioEngine_.seekSec(audioActions.seekTargetSec);
        raceSession_.syncAfterSeek(clock_.syncedAudioTime(audioEngine_.getPlaybackTimeSec()));
        postTrackTimerSec_ = 0.0;
    }
    if (audioActions.triggerOrbSfx) {
        audioEngine_.triggerSfx(SfxType::OrbPerfect);
        particles_.emitOrbBurst(glm::vec3(vehicle_.positionX(), 0.72f, -0.75f),
                                glm::vec4(0.0f, 0.941f, 1.0f, 1.0f),
                                true);
    }
    if (audioActions.triggerCrashSfx) {
        audioEngine_.triggerSfx(SfxType::Crash);
        camera_.triggerShake(0.42f, 0.22f);
        bridge_.triggerHapticFeedback(145);
        particles_.emitSparks(glm::vec3(vehicle_.positionX(), 0.55f, -0.55f),
                              RaceSession::kCrashSparkCount,
                              glm::vec4(1.0f, 0.24f, 0.06f, 1.0f));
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
