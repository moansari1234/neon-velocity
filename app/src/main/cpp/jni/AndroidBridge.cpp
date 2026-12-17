#include "jni/AndroidBridge.hpp"

#include "audio/LiveBeatPredictor.hpp"

#include <android/log.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <thread>
#include <utility>

namespace neon {

namespace {

constexpr const char* kLogTag = "NeonAndroidBridge";
constexpr std::size_t kMailboxQueueCapacity = 16;

template <typename T, std::size_t Cap>
struct FixedQueue {
    std::array<T, Cap> items{};
    std::size_t head = 0;
    std::size_t count = 0;

    void clear() noexcept {
        for (auto& item : items) {
            item = T{};
        }
        head = 0;
        count = 0;
    }

    bool empty() const noexcept { return count == 0; }

    T& back() noexcept { return items[(head + count - 1u) % Cap]; }

    void pushOverwriteOldest(T&& value) noexcept {
        if (count < Cap) {
            items[(head + count) % Cap] = std::move(value);
            ++count;
        } else {
            items[head] = std::move(value);
            head = (head + 1u) % Cap;
        }
    }

    bool pop(T& out) noexcept {
        if (count == 0u) {
            return false;
        }
        out = std::move(items[head]);
        items[head] = T{};
        head = (head + 1u) % Cap;
        --count;
        return true;
    }
};

struct BridgeEventMailbox {
    std::atomic<bool> hasLocalAudio{false};
    std::atomic<bool> hasYouTubeState{false};
    std::atomic<bool> hasCaptureStatus{false};
    std::atomic<bool> hasAudioFocus{false};

    std::mutex mutex;
    LocalAudioSelectionEvent localAudio;
    FixedQueue<YouTubeStateEvent, kMailboxQueueCapacity> youTubeQueue;
    FixedQueue<AudioCaptureStatusEvent, kMailboxQueueCapacity> captureQueue;
    FixedQueue<AudioFocusEvent, kMailboxQueueCapacity> audioFocusQueue;

    void resetAll() noexcept {
        std::lock_guard<std::mutex> lock(mutex);
        localAudio = LocalAudioSelectionEvent{};
        youTubeQueue.clear();
        captureQueue.clear();
        audioFocusQueue.clear();
        hasLocalAudio.store(false, std::memory_order_release);
        hasYouTubeState.store(false, std::memory_order_release);
        hasCaptureStatus.store(false, std::memory_order_release);
        hasAudioFocus.store(false, std::memory_order_release);
    }
};

BridgeEventMailbox gMailbox;
std::atomic<LiveBeatPredictor*> gLiveBeatPredictor{nullptr};
std::atomic<int32_t> gLivePcmReaders{0};

jmethodID lookupMethod(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    jmethodID mid = env->GetMethodID(cls, name, sig);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        __android_log_print(ANDROID_LOG_WARN,
                            kLogTag,
                            "Method %s %s not found on MainActivity",
                            name,
                            sig);
        return nullptr;
    }
    return mid;
}

std::string jstringToStdString(JNIEnv* env, jstring jstr) {
    if (!env || !jstr) {
        return {};
    }
    const char* chars = env->GetStringUTFChars(jstr, nullptr);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return {};
    }
    if (!chars) {
        return {};
    }
    std::string result(chars);
    env->ReleaseStringUTFChars(jstr, chars);
    return result;
}

struct ScopedJniEnv {
    JavaVM* vm = nullptr;
    JNIEnv* env = nullptr;
    bool attachedHere = false;

    explicit ScopedJniEnv(JavaVM* jvm) noexcept : vm(jvm) {
        if (!vm) {
            return;
        }
        const jint res = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
        if (res == JNI_EDETACHED) {
            if (vm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
                attachedHere = true;
            } else {
                env = nullptr;
            }
        } else if (res != JNI_OK) {
            env = nullptr;
        }
    }

    ~ScopedJniEnv() {
        if (attachedHere && vm) {
            vm->DetachCurrentThread();
        }
    }

    ScopedJniEnv(const ScopedJniEnv&) = delete;
    ScopedJniEnv& operator=(const ScopedJniEnv&) = delete;
};

}  // namespace

ScopedJniThreadAttach::ScopedJniThreadAttach(JavaVM* vm) noexcept : vm_(vm) {
    if (!vm_) {
        return;
    }
    JNIEnv* env = nullptr;
    const jint res = vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (res == JNI_EDETACHED) {
        if (vm_->AttachCurrentThread(&env, nullptr) == JNI_OK) {
            attachedHere_ = true;
        }
    }
}

ScopedJniThreadAttach::~ScopedJniThreadAttach() {
    if (attachedHere_ && vm_) {
        vm_->DetachCurrentThread();
    }
}

AndroidBridge::~AndroidBridge() {
    shutdown();
}

void AndroidBridge::initialize(JavaVM* vm,
                               jobject activityObj,
                               AAssetManager* assetManager,
                               const char* internalDataPath) {
    shutdown();
    gMailbox.resetAll();

    vm_ = vm;
    assetManager_ = assetManager;
    internalDataPath_ = (internalDataPath != nullptr) ? internalDataPath : "";

    if (!vm_ || !activityObj) {
        return;
    }

    ScopedJniEnv jni(vm_);
    if (!jni.env) {
        return;
    }

    activityGlobalRef_ = jni.env->NewGlobalRef(activityObj);
    if (!activityGlobalRef_) {
        return;
    }

    jclass activityCls = jni.env->GetObjectClass(activityGlobalRef_);
    if (activityCls) {
        hapticMethodId_ = lookupMethod(jni.env, activityCls, "triggerHapticFeedback", "(I)V");
        openLocalAudioPickerMethodId_ = lookupMethod(jni.env, activityCls, "openLocalAudioPicker", "()V");
        openYouTubePlayerMethodId_ =
            lookupMethod(jni.env, activityCls, "openYouTubePlayer", "(Ljava/lang/String;)V");
        controlYouTubePlayerMethodId_ =
            lookupMethod(jni.env, activityCls, "controlYouTubePlayer", "(Ljava/lang/String;)V");
        requestAudioCaptureMethodId_ =
            lookupMethod(jni.env, activityCls, "requestAudioCapturePermission", "()V");
        stopAudioCaptureMethodId_ = lookupMethod(jni.env, activityCls, "stopAudioCapture", "()V");
        requestAudioFocusMethodId_ = lookupMethod(jni.env, activityCls, "requestAudioFocus", "()Z");
        abandonAudioFocusMethodId_ = lookupMethod(jni.env, activityCls, "abandonAudioFocus", "()V");
        jni.env->DeleteLocalRef(activityCls);
    }
}

void AndroidBridge::shutdown() {
    setLiveBeatPredictor(nullptr);

    if (vm_ && activityGlobalRef_) {
        ScopedJniEnv jni(vm_);
        if (jni.env) {
            jni.env->DeleteGlobalRef(activityGlobalRef_);
        }
    }
    activityGlobalRef_ = nullptr;
    hapticMethodId_ = nullptr;
    openLocalAudioPickerMethodId_ = nullptr;
    openYouTubePlayerMethodId_ = nullptr;
    controlYouTubePlayerMethodId_ = nullptr;
    requestAudioCaptureMethodId_ = nullptr;
    stopAudioCaptureMethodId_ = nullptr;
    requestAudioFocusMethodId_ = nullptr;
    abandonAudioFocusMethodId_ = nullptr;
    vm_ = nullptr;
}

void AndroidBridge::setLiveBeatPredictor(LiveBeatPredictor* predictor) noexcept {
    gLiveBeatPredictor.store(predictor, std::memory_order_seq_cst);
    if (predictor == nullptr) {
        while (gLivePcmReaders.load(std::memory_order_seq_cst) > 0) {
            std::this_thread::yield();
        }
    }
}

void AndroidBridge::triggerHapticFeedback(int32_t intensity) const {
    if (!vm_ || !activityGlobalRef_ || !hapticMethodId_) {
        return;
    }
    ScopedJniEnv jni(vm_);
    if (!jni.env) {
        return;
    }
    jni.env->CallVoidMethod(activityGlobalRef_, hapticMethodId_, static_cast<jint>(intensity));
    if (jni.env->ExceptionCheck()) {
        jni.env->ExceptionClear();
    }
}

void AndroidBridge::callVoidMethod(jmethodID methodId) const {
    if (!vm_ || !activityGlobalRef_ || !methodId) {
        return;
    }
    ScopedJniEnv jni(vm_);
    if (!jni.env) {
        return;
    }
    jni.env->CallVoidMethod(activityGlobalRef_, methodId);
    if (jni.env->ExceptionCheck()) {
        jni.env->ExceptionClear();
    }
}

bool AndroidBridge::callBoolMethod(jmethodID methodId) const {
    if (!vm_ || !activityGlobalRef_ || !methodId) {
        return false;
    }
    ScopedJniEnv jni(vm_);
    if (!jni.env) {
        return false;
    }
    const jboolean result = jni.env->CallBooleanMethod(activityGlobalRef_, methodId);
    if (jni.env->ExceptionCheck()) {
        jni.env->ExceptionClear();
        return false;
    }
    return result == JNI_TRUE;
}

void AndroidBridge::callStringVoidMethod(jmethodID methodId, const char* arg) const {
    if (!vm_ || !activityGlobalRef_ || !methodId) {
        return;
    }
    ScopedJniEnv jni(vm_);
    if (!jni.env) {
        return;
    }
    jstring jArg = jni.env->NewStringUTF(arg != nullptr ? arg : "");
    if (jni.env->ExceptionCheck()) {
        jni.env->ExceptionClear();
        return;
    }
    jni.env->CallVoidMethod(activityGlobalRef_, methodId, jArg);
    if (jni.env->ExceptionCheck()) {
        jni.env->ExceptionClear();
    }
    if (jArg) {
        jni.env->DeleteLocalRef(jArg);
    }
}

void AndroidBridge::openLocalAudioPicker() const {
    callVoidMethod(openLocalAudioPickerMethodId_);
}

void AndroidBridge::openYouTubePlayer(const char* videoIdOrUrl) const {
    callStringVoidMethod(openYouTubePlayerMethodId_, videoIdOrUrl);
}

void AndroidBridge::controlYouTubePlayer(const char* action) const {
    callStringVoidMethod(controlYouTubePlayerMethodId_, action);
}

void AndroidBridge::requestAudioCapturePermission() const {
    callVoidMethod(requestAudioCaptureMethodId_);
}

void AndroidBridge::stopAudioCapture() const {
    callVoidMethod(stopAudioCaptureMethodId_);
}

bool AndroidBridge::requestAudioFocus() const {
    return callBoolMethod(requestAudioFocusMethodId_);
}

void AndroidBridge::abandonAudioFocus() const {
    callVoidMethod(abandonAudioFocusMethodId_);
}

bool AndroidBridge::pollLocalAudioSelected(LocalAudioSelectionEvent& outEvent) {
    if (!gMailbox.hasLocalAudio.load(std::memory_order_acquire)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(gMailbox.mutex);
    if (!gMailbox.hasLocalAudio.load(std::memory_order_relaxed)) {
        return false;
    }
    outEvent = std::move(gMailbox.localAudio);
    gMailbox.localAudio = LocalAudioSelectionEvent{};
    gMailbox.hasLocalAudio.store(false, std::memory_order_release);
    return true;
}

bool AndroidBridge::pollYouTubeStateChanged(YouTubeStateEvent& outEvent) {
    if (!gMailbox.hasYouTubeState.load(std::memory_order_acquire)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(gMailbox.mutex);
    if (!gMailbox.youTubeQueue.pop(outEvent)) {
        gMailbox.hasYouTubeState.store(false, std::memory_order_release);
        return false;
    }
    gMailbox.hasYouTubeState.store(!gMailbox.youTubeQueue.empty(), std::memory_order_release);
    return true;
}

bool AndroidBridge::pollAudioCaptureStatus(AudioCaptureStatusEvent& outEvent) {
    if (!gMailbox.hasCaptureStatus.load(std::memory_order_acquire)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(gMailbox.mutex);
    if (!gMailbox.captureQueue.pop(outEvent)) {
        gMailbox.hasCaptureStatus.store(false, std::memory_order_release);
        return false;
    }
    gMailbox.hasCaptureStatus.store(!gMailbox.captureQueue.empty(), std::memory_order_release);
    return true;
}

bool AndroidBridge::pollAudioFocusChanged(AudioFocusEvent& outEvent) {
    if (!gMailbox.hasAudioFocus.load(std::memory_order_acquire)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(gMailbox.mutex);
    if (!gMailbox.audioFocusQueue.pop(outEvent)) {
        gMailbox.hasAudioFocus.store(false, std::memory_order_release);
        return false;
    }
    gMailbox.hasAudioFocus.store(!gMailbox.audioFocusQueue.empty(), std::memory_order_release);
    return true;
}

}  // namespace neon

extern "C" {

JNIEXPORT void JNICALL
Java_com_neonvelocity_game_MainActivity_nativeOnLocalAudioSelected(
    JNIEnv* env,
    jobject /*thiz*/,
    jstring filePath,
    jstring displayName) {
    neon::LocalAudioSelectionEvent ev;
    ev.filePath = neon::jstringToStdString(env, filePath);
    ev.displayName = neon::jstringToStdString(env, displayName);

    std::lock_guard<std::mutex> lock(neon::gMailbox.mutex);
    neon::gMailbox.localAudio = std::move(ev);
    neon::gMailbox.hasLocalAudio.store(true, std::memory_order_release);
}

JNIEXPORT void JNICALL
Java_com_neonvelocity_game_MainActivity_nativePushLiveAudioPcm(
    JNIEnv* env,
    jobject /*thiz*/,
    jshortArray samples,
    jint sampleCount,
    jint sampleRate) {
    if (!env || !samples || sampleCount <= 0 || sampleRate <= 0) {
        return;
    }

    neon::gLivePcmReaders.fetch_add(1, std::memory_order_seq_cst);
    neon::LiveBeatPredictor* predictor =
        neon::gLiveBeatPredictor.load(std::memory_order_seq_cst);
    if (!predictor) {
        neon::gLivePcmReaders.fetch_sub(1, std::memory_order_seq_cst);
        return;
    }

    const jsize arrayLen = env->GetArrayLength(samples);
    const jsize total = std::min<jsize>(sampleCount, arrayLen);
    std::array<int16_t, 1024> chunk{};

    jsize offset = 0;
    while (offset < total) {
        const jsize n = std::min<jsize>(total - offset, static_cast<jsize>(chunk.size()));
        env->GetShortArrayRegion(samples, offset, n, chunk.data());
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            break;
        }
        predictor->pushLivePcm(chunk.data(),
                               static_cast<std::size_t>(n),
                               static_cast<int32_t>(sampleRate));
        offset += n;
    }
    neon::gLivePcmReaders.fetch_sub(1, std::memory_order_seq_cst);
}

JNIEXPORT void JNICALL
Java_com_neonvelocity_game_MainActivity_nativeOnYouTubeStateChanged(
    JNIEnv* env,
    jobject /*thiz*/,
    jint state,
    jfloat currentTimeSec,
    jfloat durationSec,
    jstring title) {
    neon::YouTubeStateEvent ev;
    ev.state = static_cast<int32_t>(state);
    ev.currentTimeSec = static_cast<float>(currentTimeSec);
    ev.durationSec = static_cast<float>(durationSec);
    ev.title = neon::jstringToStdString(env, title);

    std::lock_guard<std::mutex> lock(neon::gMailbox.mutex);
    if (ev.state == 1 && !neon::gMailbox.youTubeQueue.empty() &&
        neon::gMailbox.youTubeQueue.back().state == 1) {
        neon::gMailbox.youTubeQueue.back() = std::move(ev);
    } else {
        neon::gMailbox.youTubeQueue.pushOverwriteOldest(std::move(ev));
    }
    neon::gMailbox.hasYouTubeState.store(true, std::memory_order_release);
}

JNIEXPORT void JNICALL
Java_com_neonvelocity_game_MainActivity_nativeOnAudioCaptureStatus(
    JNIEnv* env,
    jobject /*thiz*/,
    jboolean active,
    jstring reason) {
    neon::AudioCaptureStatusEvent ev;
    ev.active = (active == JNI_TRUE);
    ev.reason = neon::jstringToStdString(env, reason);

    std::lock_guard<std::mutex> lock(neon::gMailbox.mutex);
    neon::gMailbox.captureQueue.pushOverwriteOldest(std::move(ev));
    neon::gMailbox.hasCaptureStatus.store(true, std::memory_order_release);
}

JNIEXPORT void JNICALL
Java_com_neonvelocity_game_MainActivity_nativeOnAudioFocusChanged(
    JNIEnv* /*env*/,
    jobject /*thiz*/,
    jint focusEvent) {
    if (focusEvent < static_cast<jint>(neon::AudioFocusEvent::Gain) ||
        focusEvent > static_cast<jint>(neon::AudioFocusEvent::BecomingNoisy)) {
        return;
    }
    const auto ev = static_cast<neon::AudioFocusEvent>(focusEvent);
    std::lock_guard<std::mutex> lock(neon::gMailbox.mutex);
    neon::gMailbox.audioFocusQueue.pushOverwriteOldest(neon::AudioFocusEvent{ev});
    neon::gMailbox.hasAudioFocus.store(true, std::memory_order_release);
}

}  // extern "C"
