#pragma once

#include <android/asset_manager.h>
#include <jni.h>

#include <cstdint>
#include <string>

namespace neon {

class LiveBeatPredictor;

/// Audio focus / becoming-noisy event delivered from Kotlin MainActivity.
enum class AudioFocusEvent : int32_t {
    Gain = 0,
    Loss = 1,
    LossTransient = 2,
    LossTransientCanDuck = 3,
    BecomingNoisy = 4
};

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

/// RAII helper keeping a long-lived native loop thread (e.g. android_main) attached to JavaVM
/// so per-frame JNI calls like haptics avoid repeated Attach/DetachCurrentThread churn.
class ScopedJniThreadAttach {
public:
    explicit ScopedJniThreadAttach(JavaVM* vm) noexcept;
    ~ScopedJniThreadAttach();

    ScopedJniThreadAttach(const ScopedJniThreadAttach&) = delete;
    ScopedJniThreadAttach& operator=(const ScopedJniThreadAttach&) = delete;

private:
    JavaVM* vm_ = nullptr;
    bool attachedHere_ = false;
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
    bool requestAudioFocus() const;
    void abandonAudioFocus() const;

    /// Thread-safe polling from the engine main loop (fast atomic check; zero locks/allocs when empty).
    bool pollLocalAudioSelected(LocalAudioSelectionEvent& outEvent);
    bool pollYouTubeStateChanged(YouTubeStateEvent& outEvent);
    bool pollAudioCaptureStatus(AudioCaptureStatusEvent& outEvent);
    bool pollAudioFocusChanged(AudioFocusEvent& outEvent);

private:
    void callVoidMethod(jmethodID methodId) const;
    bool callBoolMethod(jmethodID methodId) const;
    void callStringVoidMethod(jmethodID methodId, const char* arg) const;

    JavaVM* vm_ = nullptr;
    jobject activityGlobalRef_ = nullptr;
    jmethodID hapticMethodId_ = nullptr;
    jmethodID openLocalAudioPickerMethodId_ = nullptr;
    jmethodID openYouTubePlayerMethodId_ = nullptr;
    jmethodID controlYouTubePlayerMethodId_ = nullptr;
    jmethodID requestAudioCaptureMethodId_ = nullptr;
    jmethodID stopAudioCaptureMethodId_ = nullptr;
    jmethodID requestAudioFocusMethodId_ = nullptr;
    jmethodID abandonAudioFocusMethodId_ = nullptr;
    AAssetManager* assetManager_ = nullptr;
    std::string internalDataPath_;
};

}  // namespace neon
