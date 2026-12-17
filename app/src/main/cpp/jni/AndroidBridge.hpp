#pragma once

#include <android/asset_manager.h>
#include <jni.h>

#include <cstdint>
#include <string>

namespace neon {

class LiveBeatPredictor;

/// Event delivered from Kotlin SAF local audio picker.
struct LocalAudioSelectionEvent {
    std::string filePath;
    std::string displayName;
};

/// Event delivered from Kotlin YouTube IFrame WebView player.
struct YouTubeStateEvent {
    int32_t state = -1;
    float currentTimeSec = 0.0f;
    float durationSec = 0.0f;
    std::string title;
};

/// Event delivered from Kotlin AudioCaptureService / MediaProjection lifecycle.
struct AudioCaptureStatusEvent {
    bool active = false;
    std::string reason;
};

/// Thin JNI bridge between C++ engine and Kotlin MainActivity.
/// Compiled with -fno-exceptions; all JNI exceptions are checked and cleared safely.
class AndroidBridge {
public:
    AndroidBridge() noexcept = default;
    ~AndroidBridge();

    AndroidBridge(const AndroidBridge&) = delete;
    AndroidBridge& operator=(const AndroidBridge&) = delete;

    /// Initializes cached JNI handles from GameActivity's ANativeActivity/JavaVM.
    void initialize(JavaVM* vm,
                    jobject activityObj,
                    AAssetManager* assetManager,
                    const char* internalDataPath);

    /// Releases global JNI references on engine shutdown.
    void shutdown();

    AAssetManager* assetManager() const noexcept { return assetManager_; }
    const std::string& internalDataPath() const noexcept { return internalDataPath_; }

    /// Registers the active LiveBeatPredictor for zero-allocation JNI PCM forwarding.
    void setLiveBeatPredictor(LiveBeatPredictor* predictor) noexcept;

    /// Triggers subtle Android haptic feedback on lane switch or collision (1..255).
    void triggerHapticFeedback(int32_t intensity) const;

    /// C++ -> Kotlin MainActivity calls (via cached jmethodIDs).
    void openLocalAudioPicker() const;
    void openYouTubePlayer(const char* videoIdOrUrl) const;
    void controlYouTubePlayer(const char* action) const;
    void requestAudioCapturePermission() const;
    void stopAudioCapture() const;

    /// Thread-safe polling from the engine main loop (fast atomic check; zero locks/allocs when empty).
    bool pollLocalAudioSelected(LocalAudioSelectionEvent& outEvent);
    bool pollYouTubeStateChanged(YouTubeStateEvent& outEvent);
    bool pollAudioCaptureStatus(AudioCaptureStatusEvent& outEvent);

private:
    void callVoidMethod(jmethodID methodId) const;
    void callStringVoidMethod(jmethodID methodId, const char* arg) const;

    JavaVM* vm_ = nullptr;
    jobject activityGlobalRef_ = nullptr;
    jmethodID hapticMethodId_ = nullptr;
    jmethodID openLocalAudioPickerMethodId_ = nullptr;
    jmethodID openYouTubePlayerMethodId_ = nullptr;
    jmethodID controlYouTubePlayerMethodId_ = nullptr;
    jmethodID requestAudioCaptureMethodId_ = nullptr;
    jmethodID stopAudioCaptureMethodId_ = nullptr;
    AAssetManager* assetManager_ = nullptr;
    std::string internalDataPath_;
};

}  // namespace neon
