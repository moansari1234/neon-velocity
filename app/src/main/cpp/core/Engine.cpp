#include "core/Engine.hpp"

#include <android/configuration.h>
#include <android/log.h>
#include <android/native_window.h>
#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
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

glm::vec4 unpackRgba(uint32_t rgba) noexcept {
    return glm::vec4(
        static_cast<float>((rgba >> 24u) & 0xFFu) / 255.0f,
        static_cast<float>((rgba >> 16u) & 0xFFu) / 255.0f,
        static_cast<float>((rgba >> 8u) & 0xFFu) / 255.0f,
        static_cast<float>(rgba & 0xFFu) / 255.0f);
}

bool isDefaultColorCustomization(const VehicleColorCustomization& c) noexcept {
    const VehicleColorCustomization def{};
    return c.primaryRgba == def.primaryRgba &&
           c.trimRgba == def.trimRgba &&
           c.rimRgba == def.rimRgba &&
           c.trailRgba == def.trailRgba;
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

    const std::string& dataDir = bridge_.internalDataPath();
    const std::string cacheDir = dataDir.empty() ? std::string{} : (dataDir + "/cache");
    if (!dataDir.empty()) {
        saveManager_.init(dataDir, cacheDir);
        if (!saveManager_.load(profile_)) {
            profile_ = PlayerProfile{};
            saveManager_.saveAtomic(profile_);
        }
    } else {
        profile_ = PlayerProfile{};
    }

    fftProcessor_.init(AudioEngine::kSampleRateHz);
    if (!audioEngine_.init()) {
        __android_log_print(ANDROID_LOG_WARN, kLogTag, "AudioEngine Oboe init failed");
    }
    audioEngine_.setLooping(true);

    const SynthTrackDescriptor initialDesc = synthGen_.getDescriptor(SynthTrackId::NeonHorizon);
    screenCtx_ = ScreenContext{};
    screenCtx_.activeScreen = ScreenId::Title;
    screenCtx_.profile = &profile_;
    screenCtx_.progression = &progression_;
    screenCtx_.selectedBuiltInTrackIdx = 0;
    screenCtx_.isBuiltInTrackSelected = true;
    screenCtx_.selectedTrackHash = initialDesc.idHash;
    screenCtx_.selectedTrackTitle = initialDesc.title;
    char subBuf[96];
    std::snprintf(subBuf, sizeof(subBuf), "%.0f BPM  |  %s", initialDesc.bpm, initialDesc.musicalKey);
    screenCtx_.selectedTrackSubtitle = subBuf;
    screenCtx_.activeTrackBpm = initialDesc.bpm;
    screenCtx_.trackDurationSec = static_cast<double>(initialDesc.durationSec);
    screenCtx_.selectedRaceMode = RaceModeId::Standard;
    screenCtx_.initProgress01 = 0.0f;
    screenCtx_.initStatusText = "Synthesizing Synthwave Audio...";
    screenCtx_.initComplete = false;

    applySettingsFromProfile();
    syncLoadoutFromProfile();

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
                    syncCustomVehicleColorsToRenderer();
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
            if (screenCtx_.activeScreen != ScreenId::Paused &&
                screenCtx_.activeScreen != ScreenId::Results &&
                !(screenCtx_.activeScreen == ScreenId::Settings &&
                  screenCtx_.settingsReturnScreen == ScreenId::Paused) &&
                !userPaused_.load(std::memory_order_acquire) &&
                !trackLoading_.load(std::memory_order_acquire)) {
                audioEngine_.play();
            }
            break;

        case APP_CMD_PAUSE:
            isResumed_ = false;
            if (screenCtx_.activeScreen == ScreenId::Playing) {
                userPaused_.store(true, std::memory_order_release);
                screenCtx_.activeScreen = ScreenId::Paused;
            }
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

void Engine::applySettingsFromProfile() noexcept {
    const ProfileSettings& s = profile_.settings;
    input_.setControlScheme(s.controlScheme);
    input_.setSwipeSensitivity(s.swipeSensitivity);
    clock_.setAudioCalibrationOffsetSec(-static_cast<double>(s.latencyMs) * 0.001);
    audioEngine_.setMasterVolume(s.masterVol);
    audioEngine_.setSfxVolume(s.sfxVol);
}

void Engine::syncLoadoutFromProfile() noexcept {
    if (const auto v = Catalog::findVehicleByStringId(profile_.equipped.vehicleId)) {
        activeVehicleId_ = *v;
    } else {
        activeVehicleId_ = VehicleId::Vector84;
    }
    if (const auto m = Catalog::findMapByStringId(profile_.equipped.mapId)) {
        activeMapId_ = *m;
    } else {
        activeMapId_ = MapId::OutrunSunset;
    }
    if (const auto p = Catalog::findPaletteByStringId(profile_.equipped.paletteId)) {
        activePaletteId_ = *p;
    } else {
        activePaletteId_ = PaletteId::OutrunClassic;
    }

    screenCtx_.previewVehicleId = activeVehicleId_;
    screenCtx_.previewMapId = activeMapId_;
    screenCtx_.previewPaletteId = activePaletteId_;
    vehicle_.setHoverbikeMode(Catalog::vehicle(activeVehicleId_).isHoverbike);
    renderer_.setActiveLoadout(activeVehicleId_, activeMapId_, activePaletteId_);
    syncCustomVehicleColorsToRenderer();
}

void Engine::syncCustomVehicleColorsToRenderer() noexcept {
    const VehicleId equippedVeh =
        Catalog::findVehicleByStringId(profile_.equipped.vehicleId).value_or(VehicleId::Vector84);

    if (activeVehicleId_ != equippedVeh) {
        renderer_.setCustomVehicleColors(false, Catalog::defaultVehicleColors(activeVehicleId_));
        return;
    }

    if (isDefaultColorCustomization(profile_.equipped.vehicleColors) &&
        activeVehicleId_ != VehicleId::Vector84) {
        renderer_.setCustomVehicleColors(false, Catalog::defaultVehicleColors(activeVehicleId_));
        return;
    }

    const VehicleColorCustomization& vc = profile_.equipped.vehicleColors;
    const VehicleVisualColors custom{
        .body = unpackRgba(vc.primaryRgba),
        .trim = unpackRgba(vc.trimRgba),
        .rim = unpackRgba(vc.rimRgba),
        .trail = unpackRgba(vc.trailRgba),
    };
    renderer_.setCustomVehicleColors(true, custom);
}

void Engine::startAudioWorker() {
    std::lock_guard<std::mutex> lock(workerMutex_);
    if (audioWorkerThread_.joinable()) {
        return;
    }
    workerStop_ = false;
    requestedTrackIdx_ = 0;
    requestedRaceMode_ = RaceModeId::Standard;
    requestedStartRaceOnReady_ = false;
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

void Engine::requestTrackAndMode(int32_t index,
                                 RaceModeId mode,
                                 bool startRaceOnReady) noexcept {
    const int32_t wrapped =
        ((index % static_cast<int32_t>(SynthTrackGenerator::kTrackCount)) +
         static_cast<int32_t>(SynthTrackGenerator::kTrackCount)) %
        static_cast<int32_t>(SynthTrackGenerator::kTrackCount);
    {
        std::lock_guard<std::mutex> lock(workerMutex_);
        requestedTrackIdx_ = wrapped;
        requestedRaceMode_ = mode;
        requestedStartRaceOnReady_ = startRaceOnReady;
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
    bool track0Counted = false;
    if (preCacheComplete) {
        preCacheDone_.store(true, std::memory_order_release);
    }

    while (true) {
        int32_t targetTrack = -1;
        RaceModeId targetMode = RaceModeId::Standard;
        bool startRaceFlag = false;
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
                startRaceFlag = requestedStartRaceOnReady_;
                hasPendingTrackRequest_ = false;
                requestedStartRaceOnReady_ = false;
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
                        pendingStartRaceOnLoad_ = startRaceFlag;
                        hasPendingBeatMap_.store(true, std::memory_order_release);
                    }

                    if (!userPaused_.load(std::memory_order_acquire) &&
                        allowAudioAutoPlay_.load(std::memory_order_acquire) &&
                        !startRaceFlag) {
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
            if (targetTrack == 0 && !track0Counted) {
                track0Counted = true;
                cachedBuiltInCount_.fetch_add(1, std::memory_order_acq_rel);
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
                cachedBuiltInCount_.fetch_add(1, std::memory_order_acq_rel);
            } else {
                preCacheComplete = true;
                preCacheDone_.store(true, std::memory_order_release);
            }
        }
    }
}

void Engine::restartCurrentRace(bool resetAudioClock) noexcept {
    audioEngine_.setLooping(false);
    raceSession_.start(activeBeatMap_, activeRaceMode_);
    activeTrackHash_ = activeBeatMap_.metadata.idHash.empty()
                           ? std::string("neon_horizon")
                           : activeBeatMap_.metadata.idHash;
    activeTrackIsBuiltIn_ = activeBeatMap_.metadata.isBuiltIn;
    activeRaceRecorded_ = false;
    vehicle_.reset(1);
    camera_.setGarageTurntable(false);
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

void Engine::enterMenuCruise() noexcept {
    userPaused_.store(false, std::memory_order_release);
    activeRaceRecorded_ = false;
    camera_.setCinematicMode(false);
    camera_.setGarageTurntable(screenCtx_.activeScreen == ScreenId::Garage,
                               screenCtx_.garageOrbitYawRad,
                               screenCtx_.garageOrbitPitchDeg);
    vehicle_.reset(1);
    syncLoadoutFromProfile();
    audioEngine_.setLooping(true);
    if (!audioEngine_.isPlaying()) {
        if (audioEngine_.isTrackFinished()) {
            audioEngine_.seekSec(0.0);
        }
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

void Engine::finalizeCompletedOrFailedRace() noexcept {
    if (activeRaceRecorded_) {
        return;
    }
    activeRaceRecorded_ = true;
    audioEngine_.pause();

    const RaceScoreState& st = raceSession_.state();
    RunSummaryInput runIn;
    runIn.mode = activeRaceMode_;
    runIn.perfects = st.perfectCount;
    runIn.goods = st.goodCount;
    runIn.totalOrbs = st.totalOrbsSeen;
    runIn.obstacleHits = st.hitCount;
    runIn.songPlayedSec = st.isFailed
                              ? st.elapsedSec
                              : std::max(st.elapsedSec, activeBeatMap_.metadata.durationSec);
    runIn.isDnf = st.isFailed;
    runIn.currentLevel = std::max<uint32_t>(1u, profile_.level);
    runIn.currentXpIntoLevel = profile_.xp;
    runIn.isFreshTrack = ProgressionSystem::isFreshTrack(profile_, activeTrackHash_);
    runIn.isFirstClear = ProgressionSystem::isFirstBuiltInClear(
        profile_, activeTrackHash_, activeTrackIsBuiltIn_);

    bool isNewBest = false;
    const RewardBreakdown reward = progression_.applyRunToProfile(
        profile_,
        activeTrackHash_,
        activeTrackIsBuiltIn_,
        runIn,
        st.score,
        st.maxCombo,
        &isNewBest);

    if (saveManager_.isInitialized()) {
        saveManager_.saveAtomic(profile_);
    }

    screenCtx_.lastRunInput = runIn;
    screenCtx_.lastReward = reward;
    screenCtx_.lastRunIsNewBest = isNewBest;
    screenCtx_.lastRunWasDnf = st.isFailed;
    screenCtx_.activeScreen = ScreenId::Results;
}

void Engine::handleScreenActions(const SynthTrackDescriptor& currDesc) noexcept {
    if (screenCtx_.applySettingsRequested) {
        applySettingsFromProfile();
    }

    if (screenCtx_.resetProfileRequested) {
        if (saveManager_.isInitialized()) {
            saveManager_.resetProfile(profile_);
        } else {
            profile_ = PlayerProfile{};
        }
        applySettingsFromProfile();
        syncLoadoutFromProfile();
        screenCtx_.previewLoadoutChanged = true;
    }

    if (screenCtx_.saveProfileRequested && saveManager_.isInitialized()) {
        saveManager_.saveAtomic(profile_);
    }

    if (screenCtx_.previewLoadoutChanged) {
        activeVehicleId_ = screenCtx_.previewVehicleId;
        activeMapId_ = screenCtx_.previewMapId;
        activePaletteId_ = screenCtx_.previewPaletteId;
        vehicle_.setHoverbikeMode(Catalog::vehicle(activeVehicleId_).isHoverbike);
        renderer_.setActiveLoadout(activeVehicleId_, activeMapId_, activePaletteId_);
        syncCustomVehicleColorsToRenderer();
    }

    if (screenCtx_.triggerMetronomeClickRequested) {
        audioEngine_.triggerSfx(SfxType::MetronomeClick);
    }

    if (screenCtx_.browseLocalMusicRequested) {
        bridge_.openLocalAudioPicker();
    }

    if (screenCtx_.requestAudioCaptureRequested) {
        bridge_.requestAudioCapturePermission();
    }

    if (screenCtx_.openYouTubeRequested) {
        if (!screenCtx_.requestedYouTubeUrl.empty()) {
            SaveManager::pushRecentYouTubeUrl(profile_, screenCtx_.requestedYouTubeUrl);
            if (saveManager_.isInitialized()) {
                saveManager_.saveAtomic(profile_);
            }
            bridge_.openYouTubePlayer(screenCtx_.requestedYouTubeUrl.c_str());
        } else {
            bridge_.openYouTubePlayer("https://www.youtube.com");
        }
    }

    if (screenCtx_.previewBuiltInTrackRequested && screenCtx_.previewBuiltInTrackIdx >= 0) {
        userPaused_.store(false, std::memory_order_release);
        audioEngine_.setLooping(true);
        requestTrackAndMode(screenCtx_.previewBuiltInTrackIdx, screenCtx_.selectedRaceMode, false);
    }

    if (screenCtx_.startRaceRequested) {
        syncLoadoutFromProfile();
        camera_.setGarageTurntable(false);
        userPaused_.store(false, std::memory_order_release);
        activeRaceRecorded_ = false;
        const int32_t targetIdx = screenCtx_.selectedBuiltInTrackIdx;
        const RaceModeId targetMode = screenCtx_.selectedRaceMode;
        const int32_t currentIdx = activeTrackIdx_.load(std::memory_order_acquire);

        if (currentIdx == targetIdx &&
            activeRaceMode_ == targetMode &&
            !trackLoading_.load(std::memory_order_acquire) &&
            !activeBeatMap_.beats.empty()) {
            restartCurrentRace(true);
            screenCtx_.activeScreen = ScreenId::Playing;
        } else {
            audioEngine_.setLooping(false);
            requestTrackAndMode(targetIdx, targetMode, true);
            screenCtx_.activeScreen = ScreenId::Playing;
        }
    } else if (screenCtx_.restartRaceRequested) {
        syncLoadoutFromProfile();
        camera_.setGarageTurntable(false);
        restartCurrentRace(true);
        screenCtx_.activeScreen = ScreenId::Playing;
    } else if (screenCtx_.pauseRaceRequested) {
        userPaused_.store(true, std::memory_order_release);
        audioEngine_.pause();
        screenCtx_.activeScreen = ScreenId::Paused;
    } else if (screenCtx_.resumeRaceAfterCountdownRequested) {
        userPaused_.store(false, std::memory_order_release);
        audioEngine_.play();
        screenCtx_.activeScreen = ScreenId::Playing;
    } else if (screenCtx_.quitToMenuRequested) {
        const ScreenId dest = screenCtx_.hasNavigationRequest
                                  ? screenCtx_.requestedNextScreen
                                  : ScreenId::MainMenu;
        screenCtx_.activeScreen = dest;
        enterMenuCruise();
        screenCtx_.hasNavigationRequest = false;
    }

    if (screenCtx_.hasNavigationRequest) {
        const ScreenId prev = screenCtx_.activeScreen;
        screenCtx_.activeScreen = screenCtx_.requestedNextScreen;
        if (screenCtx_.activeScreen == ScreenId::Garage) {
            camera_.setGarageTurntable(true,
                                       screenCtx_.garageOrbitYawRad,
                                       screenCtx_.garageOrbitPitchDeg);
        } else if (prev == ScreenId::Garage) {
            camera_.setGarageTurntable(false);
        }
    }

    (void)currDesc;
}

void Engine::tickAndRender(android_app* app) {
    const double frameStartSec = clock_.elapsedSec();
    const double dtSec = clock_.tick();
    accumulatorSec_ = std::min(accumulatorSec_ + dtSec,
                               static_cast<double>(kFixedDt) * kMaxSubstepsPerFrame);

    audioEngine_.maintainStream();
    updateLiveSpectrum(static_cast<float>(dtSec));

    if (hasPendingBeatMap_.exchange(false, std::memory_order_acq_rel)) {
        bool startRaceNow = false;
        {
            std::lock_guard<std::mutex> mapLock(pendingMapMutex_);
            activeBeatMap_ = std::move(pendingBeatMap_);
            activeRaceMode_ = pendingBeatMapMode_;
            startRaceNow = pendingStartRaceOnLoad_;
            pendingStartRaceOnLoad_ = false;
        }
        if (startRaceNow || screenCtx_.activeScreen == ScreenId::Playing) {
            restartCurrentRace(true);
        } else {
            activeTrackHash_ = activeBeatMap_.metadata.idHash.empty()
                                   ? std::string("neon_horizon")
                                   : activeBeatMap_.metadata.idHash;
            activeTrackIsBuiltIn_ = activeBeatMap_.metadata.isBuiltIn;
            trackGen_.setBpm(activeBeatMap_.metadata.bpm);
            audioEngine_.setLooping(true);
        }
    }

    const bool loadingNow = trackLoading_.load(std::memory_order_acquire);
    const bool userPausedNow = userPaused_.load(std::memory_order_acquire);
    const RaceModeConfig modeCfg = getRaceModeConfig(activeRaceMode_);

    // Poll GameActivity input buffers once per rendered frame
    const InputActions actions = input_.poll(app, &uiManager_);
    if (actions.pausePressed) {
        if (screenCtx_.activeScreen == ScreenId::Playing) {
            userPaused_.store(true, std::memory_order_release);
            audioEngine_.pause();
            screenCtx_.activeScreen = ScreenId::Paused;
        } else if (screenCtx_.activeScreen == ScreenId::Settings) {
            screenCtx_.activeScreen = screenCtx_.settingsReturnScreen;
        } else if (screenCtx_.activeScreen == ScreenId::MusicHub ||
                   screenCtx_.activeScreen == ScreenId::Garage ||
                   screenCtx_.activeScreen == ScreenId::MapMode) {
            screenCtx_.activeScreen = ScreenId::MainMenu;
            camera_.setGarageTurntable(false);
            syncLoadoutFromProfile();
        }
    }

    const bool isGameplayPlaying = (screenCtx_.activeScreen == ScreenId::Playing);
    const bool isPausedState = (screenCtx_.activeScreen == ScreenId::Paused) ||
                               (screenCtx_.activeScreen == ScreenId::Settings &&
                                screenCtx_.settingsReturnScreen == ScreenId::Paused);
    const bool isMenuCruise = !isGameplayPlaying && !isPausedState;
    const bool raceActive = isGameplayPlaying && !loadingNow && !userPausedNow &&
                            !raceSession_.state().isFailed &&
                            !raceSession_.state().isFinished;

    if (actions.resetPressed && isGameplayPlaying && !loadingNow) {
        restartCurrentRace(true);
    }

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

    if (isGameplayPlaying && audioEngine_.isTrackFinished() && !loadingNow &&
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
    const SectionType currentSection =
        isMenuCruise ? SectionType::Intro : sampleSectionAt(raceAudioTime);
    const float mapEnergy = isMenuCruise ? 0.24f : sampleBeatMapEnergyAt(raceAudioTime);
    const float combinedEnergy = audioEngine_.isPlaying()
                                     ? (0.55f * mapEnergy + 0.45f * liveSmoothEnergy_)
                                     : 0.20f;

    int32_t substeps = 0;
    while (accumulatorSec_ >= static_cast<double>(kFixedDt) && substeps < kMaxSubstepsPerFrame) {
        if (isMenuCruise) {
            camera_.setCinematicMode(false);
            if (screenCtx_.activeScreen == ScreenId::Garage) {
                camera_.setGarageTurntable(true,
                                           screenCtx_.garageOrbitYawRad,
                                           screenCtx_.garageOrbitPitchDeg);
                trackGen_.update(frameStartSec * 0.25, kFixedDt, 0.14f, SectionType::Intro);
                vehicle_.step(kFixedDt, 0.35f, 0.10f, 0.0f);
            } else {
                camera_.setGarageTurntable(false);
                trackGen_.update(frameStartSec, kFixedDt, combinedEnergy, SectionType::Intro);
                vehicle_.step(kFixedDt, 0.72f, trackGen_.curveState().smoothEnergy * 0.45f, 0.0f);
            }

            trailEmitAccumSec_ += kFixedDt;
            if (trailEmitAccumSec_ >= 0.022f) {
                trailEmitAccumSec_ -= 0.022f;
                const float carX = vehicle_.positionX();
                const PaletteColors palCols = Catalog::resolvePaletteColors(
                    activePaletteId_,
                    static_cast<float>(frameStartSec),
                    activeTrackBpm_.load(std::memory_order_acquire));
                const glm::vec4 customTrail =
                    renderer_.hasCustomVehicleColors()
                        ? renderer_.customVehicleColors().trail
                        : Catalog::defaultVehicleColors(activeVehicleId_).trail;
                const glm::vec4 trailCol = glm::mix(customTrail, palCols.secondary, 0.55f);
                if (Catalog::vehicle(activeVehicleId_).isHoverbike) {
                    const glm::vec3 centerRear(carX, 0.24f, 1.66f);
                    particles_.emitWheelTrail(centerRear, centerRear, trailCol, 0.0f);
                } else {
                    const glm::vec3 leftRear(carX - 0.94f, 0.14f, 1.45f);
                    const glm::vec3 rightRear(carX + 0.94f, 0.14f, 1.45f);
                    particles_.emitWheelTrail(leftRear, rightRear, trailCol, 0.0f);
                }
            }

            particles_.step(kFixedDt, vehicle_.forwardSpeed());
            camera_.step(kFixedDt, vehicle_.positionX(), vehicle_.rollDeg(), Camera::kBaseFovDeg);
        } else if (raceActive) {
            camera_.setGarageTurntable(false);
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
                    activePaletteId_,
                    static_cast<float>(frameStartSec),
                    activeTrackBpm_.load(std::memory_order_acquire));
                const glm::vec4 customTrail =
                    renderer_.hasCustomVehicleColors()
                        ? renderer_.customVehicleColors().trail
                        : Catalog::defaultVehicleColors(activeVehicleId_).trail;
                const glm::vec4 trailCol = glm::mix(customTrail, palCols.secondary, 0.65f);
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
            // Frozen simulation when Paused or loading during race
            camera_.step(kFixedDt, vehicle_.positionX(), vehicle_.rollDeg(), camera_.fovDeg());
        }

        accumulatorSec_ -= static_cast<double>(kFixedDt);
        ++substeps;
    }

    // Dispatch accumulated audio/haptic/particle events from active gameplay
    if (isGameplayPlaying) {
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

        if (events.raceFailed || events.raceCompleted ||
            raceSession_.state().isFailed || raceSession_.state().isFinished) {
            finalizeCompletedOrFailedRace();
        }
    }

    const float alpha = static_cast<float>(accumulatorSec_ / static_cast<double>(kFixedDt));
    const double simEndSec = clock_.elapsedSec();

    // Render MRT HDR Scene + Bloom + ACES Composite + 9-Screen ImGui UI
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
                          isMenuCruise ? menuIdleSession_ : raceSession_,
                          particles_,
                          isMenuCruise ? frameStartSec : raceAudioTime,
                          alpha,
                          elapsedTimeSec,
                          profile_.settings.graphicsTier);

    const int32_t currIdx = activeTrackIdx_.load(std::memory_order_acquire);
    const SynthTrackDescriptor currDesc = synthGen_.getDescriptor(
        SynthTrackGenerator::trackIdFromIndex(static_cast<std::size_t>(currIdx)));

    // Populate ScreenContext for current frame & render active screen
    screenCtx_.clearFrameActions();
    screenCtx_.viewportWidth = static_cast<float>(renderer_.width());
    screenCtx_.viewportHeight = static_cast<float>(renderer_.height());
    screenCtx_.densityScale = renderer_.densityScale();
    screenCtx_.dtSec = static_cast<float>(dtSec);
    screenCtx_.elapsedTimeSec = elapsedTimeSec;
    screenCtx_.timingStats = timingStats_;
    screenCtx_.profile = &profile_;
    screenCtx_.progression = &progression_;

    const int32_t cachedCount = cachedBuiltInCount_.load(std::memory_order_acquire);
    const bool preDone = preCacheDone_.load(std::memory_order_acquire);
    const float rawInitProg =
        preDone ? (loadingNow ? 0.85f : 1.0f)
                : std::clamp(static_cast<float>(cachedCount) /
                                 static_cast<float>(SynthTrackGenerator::kTrackCount),
                             0.05f,
                             0.95f);
    screenCtx_.initProgress01 = rawInitProg;
    screenCtx_.initComplete = preDone && !loadingNow;
    screenCtx_.initStatusText =
        screenCtx_.initComplete ? "Ready — Tap Anywhere to Drive"
                                : "Synthesizing Synthwave Audio...";

    screenCtx_.activeTrackBpm = activeTrackBpm_.load(std::memory_order_acquire);
    screenCtx_.trackPlaybackSec = rawAudioTime;
    screenCtx_.trackDurationSec = audioEngine_.getTrackDurationSec();
    screenCtx_.audioPlaying = audioEngine_.isPlaying();
    screenCtx_.trackLoading = loadingNow;
    screenCtx_.liveSpectrum = &liveSpectrum_;
    screenCtx_.liveBassPulse = liveBassPulse_;
    screenCtx_.raceScore = &raceSession_.state();
    screenCtx_.currentPlayerLane = vehicle_.targetLane();

    uiManager_.beginFrame(static_cast<float>(dtSec));
    uiManager_.renderScreen(screenCtx_);
    uiManager_.endFrame();

    handleScreenActions(currDesc);

    const bool autoPlayAllowed =
        (screenCtx_.activeScreen != ScreenId::Paused) &&
        (screenCtx_.activeScreen != ScreenId::Results) &&
        !(screenCtx_.activeScreen == ScreenId::Settings &&
          screenCtx_.settingsReturnScreen == ScreenId::Paused);
    allowAudioAutoPlay_.store(autoPlayAllowed, std::memory_order_release);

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
