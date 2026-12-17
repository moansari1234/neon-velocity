# Neon Velocity

**Neon Velocity** is an Android C++20 synthwave rhythm racer built on **OpenGL ES 3.0**, **AGDK `GameActivity`**, **Google Oboe**, **KissFFT**, and **Dear ImGui**, with a thin Kotlin Android OS bridge.

---

## Features

- **Dual Audio & Beat-Sync Architecture**
  - **5 Built-In Procedural Synthwave Tracks** (`SynthTrackGenerator`): *Neon Horizon*, *Cyber Drift*, *Chrome Pulse*, *Vapor Grid*, and *Overclocked* synthesized to 44.1 kHz stereo float PCM and cached as `.wav`.
  - **Offline Beat Analysis & Caching** (`OfflineBeatAnalyzer` + `FFTProcessor`): 1024-pt Hann-window KissFFT spectral flux onset detection, autocorrelation BPM estimation, energy curves, and hash-keyed `BeatMap` caching with guaranteed open-lane safety (`safeLane` invariant).
  - **Local Audio Import** (`LocalAudioPicker`): Android Storage Access Framework (`ACTION_OPEN_DOCUMENT`) decoding MP3, WAV, and OGG (`dr_mp3`, `dr_wav`, `stb_vorbis`).
  - **YouTube Live Mode** (`YouTubePlayerOverlay` + `AudioCaptureService` + `LiveBeatPredictor`): Compliant PiP YouTube IFrame WebView paired with Android `MediaProjection` `AudioPlaybackCapture` (API 29+) for live 32-band spectrum & beat prediction, with automatic Tap-BPM / preset BPM fallback.
  - **Audio Latency Calibration**: Interactive metronome offset calibration (`-200 ms` to `+200 ms` in `5 ms` steps).

- **3D OpenGL ES 3.0 Rendering Pipeline**
  - Curved-horizon vertex shader bending driven by track energy and phrase dynamics.
  - MRT `GL_RGBA16F` HDR scene + emissive pass, quarter-res ping-pong Gaussian Bloom, ACES Filmic tone mapping, Overdrive chromatic aberration, and a 512-slot GPU-instanced additive particle pool.
  - **Low / Medium / High** graphics presets scaling bloom blur iterations, particle caps/emissions, chromatic aberration, and 60 / 120 Hz pacing.

- **Content, Modes & Progression**
  - **4 Procedural Vehicles**: *Vector-84*, *Apex V8*, *Pulse-X*, *Hyperion GT*.
  - **5 Audio-Reactive Maps**: *Outrun Sunset*, *Cyberpunk Metropolis*, *Vaporwave Ocean Grid*, *Neon Hyperspace Tunnel*, *Orbital Space Ring*.
  - **6 Neon Palettes** + custom per-slot vehicle colors.
  - **4 Race Modes**: *Standard*, *Zen*, *Hardcore*, *Cinematic*.
  - **Progression & Atomic Persistence** (`ProgressionSystem` + `SaveManager`): Accuracy/rank scoring, XP leveling, Beat Credits, and atomic temp-write + rename `profile.json` persistence across 9 Dear ImGui screens.

- **Controls, Lifecycle & Haptics**
  - **3 Touch Control Schemes** (*Swipe*, *Split-Tap*, *Direct 3-Lane Drag Bar*) plus keyboard (`A`/`D`, Arrow keys, `Esc`/Back) and gamepad D-pad/Left Stick input.
  - **Hardened Android Lifecycle**: Clean pause transitions, EGL surface destruction/recreation, Oboe stream recovery, audio focus loss / `ACTION_AUDIO_BECOMING_NOISY` handling, and off-thread Android haptics on lane switches and crashes.

---

## Tech Stack & Requirements

| Component | Details |
| :--- | :--- |
| **Android SDK** | `compileSdk = 35`, `targetSdk = 35`, `minSdk = 26` (`AudioPlaybackCapture` API 29+) |
| **JDK / Gradle** | Java 17, Gradle `8.14.3`, AGP `8.13.0`, Kotlin `2.2.10` |
| **NDK / CMake** | Android NDK `27.3.13750724`, CMake `3.31.6`, C++20 (`c++_shared`) |
| **ABIs** | `arm64-v8a`, `armeabi-v7a`, `x86_64` |
| **Android Prefab** | `androidx.games:games-activity:4.4.2`, `com.google.oboe:oboe:1.11.2` |
| **CMake FetchContent** | `glm` `1.0.1`, `nlohmann/json` `v3.11.3`, `kissfft` `131.2.0`, `imgui` `v1.91.8`, `Catch2` `v3.8.0` (tests) |

---

## Repository Structure

```text
.
├── .github/workflows/build-apk.yml   # CI: desktop Catch2 tests + Android Debug/Release APKs
├── build.gradle.kts / settings.gradle.kts
├── HANDOFF.md                        # Full technical & QA specification
└── app/
    ├── build.gradle.kts
    └── src/
        ├── main/
        │   ├── AndroidManifest.xml
        │   ├── assets/shaders/       # GLSL ES 3.00 vertex & fragment shaders
        │   ├── cpp/
        │   │   ├── audio/            # Oboe engine, decoders, synth generator, KissFFT, beat analyzers
        │   │   ├── core/             # Fixed-step 120 Hz Engine, InputManager, Time, SPSC ring buffer
        │   │   ├── gameplay/         # RaceSession, VehicleController, TrackGenerator, Catalog, RaceMode
        │   │   ├── jni/              # AndroidBridge (C++ <-> Kotlin)
        │   │   ├── progression/      # ProgressionSystem & atomic SaveManager
        │   │   ├── render/           # Renderer, PostProcess, ParticleSystem, Camera, procedural meshes
        │   │   ├── third_party/      # dr_mp3.h, dr_wav.h, stb_vorbis.c
        │   │   └── ui/               # ImGui UIManager & 9 screens
        │   └── java/com/neonvelocity/game/
        │       ├── MainActivity.kt
        │       ├── LocalAudioPicker.kt
        │       ├── YouTubePlayerOverlay.kt
        │       ├── AudioCaptureManager.kt
        │       └── AudioCaptureService.kt
        └── test/cpp/                 # Host desktop Catch2 test suite
```

---

## Building & Testing

### 1. Android APKs

Ensure **Android SDK 35**, **NDK `27.3.13750724`**, **CMake `3.31.6`**, and **JDK 17** are installed (CMake downloads GLM, nlohmann/json, KissFFT, and Dear ImGui on first configure).

**Linux / macOS:**
```bash
./gradlew assembleDebug
./gradlew assembleRelease   # produces unsigned release APK
```

**Windows (PowerShell):**
```powershell
.\gradlew.bat assembleDebug
.\gradlew.bat assembleRelease
```

APK outputs:
- Debug: `app/build/outputs/apk/debug/app-debug.apk`
- Release (unsigned): `app/build/outputs/apk/release/app-release-unsigned.apk`

Install the debug APK to a USB-connected device:
```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

### 2. Desktop Catch2 Unit Tests

The platform-independent C++20 core (`neonvelocity_core`) compiles and runs Catch2 unit tests natively on desktop without Android NDK:

```bash
cmake -S app/src/test/cpp -B build_test
cmake --build build_test -j
ctest --test-dir build_test --output-on-failure
```

---

## CI / Automated APK Builds

Every `push` (and manual `workflow_dispatch`) triggers [`.github/workflows/build-apk.yml`](.github/workflows/build-apk.yml):

1. **`desktop-tests`**: Configures, builds, and runs the full C++20 Catch2 test suite on `ubuntu-latest`.
2. **`build-apk`**: Installs Android SDK 35, NDK `27.3.13750724`, and CMake `3.31.6`, runs `./gradlew assembleDebug assembleRelease`, and uploads `app-debug.apk` and `app-release-unsigned.apk` as downloadable workflow artifacts.
