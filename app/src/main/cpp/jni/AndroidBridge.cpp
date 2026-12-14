#include "jni/AndroidBridge.hpp"

#include <android/log.h>

namespace neon {

namespace {
constexpr const char* kLogTag = "NeonAndroidBridge";
}  // namespace

AndroidBridge::~AndroidBridge() {
    shutdown();
}

void AndroidBridge::initialize(JavaVM* vm,
                               jobject activityObj,
                               AAssetManager* assetManager,
                               const char* internalDataPath) {
    shutdown();

    vm_ = vm;
    assetManager_ = assetManager;
    internalDataPath_ = (internalDataPath != nullptr) ? internalDataPath : "";

    if (!vm_ || !activityObj) {
        return;
    }

    JNIEnv* env = nullptr;
    bool attachedHere = false;
    const jint envRes = vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (envRes == JNI_EDETACHED) {
        if (vm_->AttachCurrentThread(&env, nullptr) == JNI_OK) {
            attachedHere = true;
        }
    }

    if (env) {
        activityGlobalRef_ = env->NewGlobalRef(activityObj);
        jclass activityCls = env->GetObjectClass(activityGlobalRef_);
        if (activityCls) {
            hapticMethodId_ = env->GetMethodID(activityCls, "triggerHapticFeedback", "(I)V");
            if (env->ExceptionCheck()) {
                env->ExceptionClear();
                hapticMethodId_ = nullptr;
                __android_log_print(ANDROID_LOG_WARN, kLogTag,
                                    "triggerHapticFeedback(I)V method not found on MainActivity");
            }
            env->DeleteLocalRef(activityCls);
        }
    }

    if (attachedHere) {
        vm_->DetachCurrentThread();
    }
}

void AndroidBridge::shutdown() {
    if (vm_ && activityGlobalRef_) {
        JNIEnv* env = nullptr;
        bool attachedHere = false;
        const jint envRes = vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
        if (envRes == JNI_EDETACHED) {
            if (vm_->AttachCurrentThread(&env, nullptr) == JNI_OK) {
                attachedHere = true;
            }
        }
        if (env) {
            env->DeleteGlobalRef(activityGlobalRef_);
        }
        if (attachedHere) {
            vm_->DetachCurrentThread();
        }
    }
    activityGlobalRef_ = nullptr;
    hapticMethodId_ = nullptr;
    vm_ = nullptr;
}

void AndroidBridge::triggerHapticFeedback(int32_t intensity) const {
    if (!vm_ || !activityGlobalRef_ || !hapticMethodId_) {
        return;
    }
    JNIEnv* env = nullptr;
    bool attachedHere = false;
    const jint envRes = vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (envRes == JNI_EDETACHED) {
        if (vm_->AttachCurrentThread(&env, nullptr) != JNI_OK) {
            return;
        }
        attachedHere = true;
    }
    if (env) {
        env->CallVoidMethod(activityGlobalRef_, hapticMethodId_, static_cast<jint>(intensity));
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        }
    }
    if (attachedHere) {
        vm_->DetachCurrentThread();
    }
}

void AndroidBridge::openLocalAudioPicker() const {
    // Implemented in Phase 6.
}

void AndroidBridge::openYouTubePlayer(const char* /*videoIdOrUrl*/) const {
    // Implemented in Phase 6.
}

void AndroidBridge::controlYouTubePlayer(const char* /*action*/) const {
    // Implemented in Phase 6.
}

void AndroidBridge::requestAudioCapturePermission() const {
    // Implemented in Phase 6.
}

void AndroidBridge::stopAudioCapture() const {
    // Implemented in Phase 6.
}

}  // namespace neon
