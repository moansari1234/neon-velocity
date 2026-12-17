# Neon Velocity — Technical & Build Reference

Detailed architecture, dependencies, controls, graphics scaling, and build/CI reference for **Neon Velocity** (`com.neonvelocity.game`).

For high-level design and QA invariants, see [`../HANDOFF.md`](../HANDOFF.md).

---

## Architecture Overview

Neon Velocity keeps >=90% of game logic, rendering, audio DSP, UI, and persistence inside C++20 (`app/src/main/cpp/`), using Kotlin (`app/src/main/java/com/neonvelocity/game/`) strictly as a thin Android OS bridge.

### Audio & Beat-Sync Pipelines

1. **Built-In Procedural Synthwave Tracks (`SynthTrackGenerator`)**
   - 5 deterministic 44.1 kHz stereo float32 tracks synthesized on first launch and cached as `.wav`:
     - *Neon Horizon* (108 BPM, 135s, A Minor)
     - *Cyber Drift* (122 BPM, 150s, D Minor)
     - *Chrome Pulse* (128 BPM, 160s, F Minor)
     - *Vapor Grid* (114 BPM, 145s, C Minor)
     - *Overclocked* (138 BPM, 170s, E Minor)
2. **Offline Beat Analysis (`OfflineBeatAnalyzer` + `FFTProcessor`)**
   - 1024-pt Hann-window KissFFT (`H = 512`), 32-band logarithmic equalizer, spectral flux onset detection, autocorrelation BPM (`75–175 BPM`), energy section curves (`INTRO`, `BUILD`, `DROP`, `BREAKDOWN`), `safeLane` invariant (never blocks all 3 lanes within 300 ms), and hash-keyed `BeatMap` JSON caching.
   - Local MP3/WAV/OGG import via Android SAF (`LocalAudioPicker`) decoded by `dr_mp3`, `dr_wav`, and `stb_vorbis`.
3. **YouTube Live Mode (`YouTubePlayerOverlay` + `AudioCaptureService` + `LiveBeatPredictor`)**
   - Compliant PiP IFrame WebView (`>= 200dp`) paired with Android 14+-safe `MediaProjection` `AudioPlaybackCapture` (`API >= 29`), real-time 60 Hz FFT + autocorrelation BPM/phase predictor, and automatic Tap-BPM / preset BPM fallback.
4. **Audio Calibration & Focus**
   - Interactive `-200 ms` to `+200 ms` (`5 ms` steps) metronome calibration for Bluetooth/wired latency compensation.
   - API 26+ `AudioFocusRequest` / `OnAudioFocusChangeListener`, `ACTION_AUDIO_BECOMING_NOISY`, and Oboe stream disconnect recovery (`streamMutex_` + 300 ms backoff).

### 3D Rendering & Graphics Tiers

- **OpenGL ES 3.0 Pipeline (`Renderer`, `PostProcessPipeline`, `ParticleSystem`)**:
  - Curved-horizon vertex bending synced to song phrase curves and bass energy.
  - MRT `GL_RGBA16F` HDR scene + emissive attachments, quarter-res ping-pong Gaussian Bloom, ACES Filmic tone mapping, Overdrive chromatic aberration, and a 512-slot zero-alloc GPU-instanced particle pool.
- **Graphics Presets**:
  - **Low**: 1 bloom blur iteration, 256 max particles (50% emission scale), 60 Hz frame pacing.
  - **Medium**: 2 bloom blur iterations, 384 max particles (75% emission scale), 60 Hz frame pacing.
  - **High**: 3 bloom blur iterations, 512 max particles (100% emission scale), Overdrive chromatic aberration, unlocked 120 Hz pacing (via `ANativeWindow_setFrameRate`).

### Controls, Content & Progression

- **Touch Control Schemes (`InputManager`)**:
  - **Swipe** (default): >36 dp horizontal drag within 220 ms switches lanes immediately on threshold crossing.
  - **Split-Tap**: Left/right screen halves shift lanes while isolating HUD/Pause zones.
  - **Direct 3-Lane Drag Bar**: Bottom drag zone maps X position directly to Lanes 0 / 1 / 2 aligned with the HUD guide bar.
  - **Hardware Input**: `A`/`D`, Left/Right Arrows, `Esc`/Back, plus Gamepad D-Pad / Left Stick / Start/Select/Menu.
- **Content Roster**: 4 vehicles (*Vector-84*, *Apex V8*, *Pulse-X*, *Hyperion GT*), 5 maps (*Outrun Sunset*, *Cyberpunk Metropolis*, *Vaporwave Ocean Grid*, *Neon Hyperspace Tunnel*, *Orbital Space Ring*), 6 neon palettes + custom per-slot colors, and 4 race modes (*Standard*, *Zen*, *Hardcore*, *Cinematic*).
- **Progression & Persistence**: Accuracy/rank multipliers, XP leveling, Beat Credits, and atomic temp-file + rename `profile.json` writes (`SaveManager`).

---

## Tech Stack & Dependencies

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
├── docs/INFO.md                      # Technical & build reference (this document)
├── HANDOFF.md                        # Full specification & QA invariants
├── build.gradle.kts / settings.gradle.kts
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

### Android APKs

Install **Android SDK 35**, **NDK `27.3.13750724`**, **CMake `3.31.6`**, and **JDK 17** (CMake downloads GLM, nlohmann/json, KissFFT, and Dear ImGui on first configure):

```bash
# Linux / macOS
./gradlew assembleDebug
./gradlew assembleRelease   # unsigned release APK
```

```powershell
# Windows (PowerShell)
.\gradlew.bat assembleDebug
.\gradlew.bat assembleRelease
```

APK outputs:
- Debug: `app/build/outputs/apk/debug/app-debug.apk`
- Release (unsigned): `app/build/outputs/apk/release/app-release-unsigned.apk`

Install the debug APK via USB:
```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

### Desktop Catch2 Unit Tests

The platform-independent C++20 core (`neonvelocity_core`) compiles and runs Catch2 tests natively on desktop:

```bash
cmake -S app/src/test/cpp -B build_test
cmake --build build_test -j
ctest --test-dir build_test --output-on-failure
```

---

## CI / Automated APK Builds

Every `push` (and manual `workflow_dispatch`) triggers [`.github/workflows/build-apk.yml`](../.github/workflows/build-apk.yml):

1. **`desktop-tests`**: Builds and runs the C++20 Catch2 suite on `ubuntu-latest`.
2. **`build-apk`**: Installs SDK 35, NDK `27.3.13750724`, and CMake `3.31.6`, runs `./gradlew assembleDebug assembleRelease`, and uploads `neon-velocity-debug-apk` and `neon-velocity-release-unsigned-apk` as workflow artifacts.
