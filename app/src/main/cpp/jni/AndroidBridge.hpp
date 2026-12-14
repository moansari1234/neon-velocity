#pragma once

#include <android/asset_manager.h>
#include <jni.h>
#include <string>

namespace neon {

/// Thin JNI bridge between C++ engine and Kotlin MainActivity.
/// Phase 1 stores the JVM/Activity/AssetManager/DataPath and supports haptic feedback.
/// Phase 5/6 extend this with SAF audio picker, YouTube overlay, and MediaProjection hooks.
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

    /// Triggers subtle Android haptic feedback on lane switch or collision (1..255).
    void triggerHapticFeedback(int32_t intensity) const;

    // Phase 6 JNI hooks (stubbed cleanly until Phase 6)
    void openLocalAudioPicker() const;
    void openYouTubePlayer(const char* videoIdOrUrl) const;
    void controlYouTubePlayer(const char* action) const;
    void requestAudioCapturePermission() const;
    void stopAudioCapture() const;

private:
    JavaVM* vm_ = nullptr;
    jobject activityGlobalRef_ = nullptr;
    jmethodID hapticMethodId_ = nullptr;
    AAssetManager* assetManager_ = nullptr;
    std::string internalDataPath_;
};

}  // namespace neon
