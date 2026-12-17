<div align="center">

# NEON VELOCITY

**Android C++20 Synthwave Rhythm Racer**

[![Build Android APK](https://github.com/moansari1234/neon-velocity/actions/workflows/build-apk.yml/badge.svg)](https://github.com/moansari1234/neon-velocity/actions/workflows/build-apk.yml)
![Platform](https://img.shields.io/badge/Android-8.0%2B_(API_26--35)-3DDC84?logo=android&logoColor=white)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)
![OpenGL ES 3.0](https://img.shields.io/badge/OpenGL_ES-3.0-5586A4?logo=opengl&logoColor=white)

<br/>

![Neon Velocity Gameplay Preview](docs/images/neon-velocity-hero.jpg)

*Ride curved neon highways synced to every beat — built with C++20, OpenGL ES 3.0, Google Oboe, KissFFT, and Dear ImGui.*

</div>

---

## Highlights

- **Race to Any Beat** — Play **5 built-in procedural synthwave tracks**, import local **MP3 / WAV / OGG** files, or race live **YouTube Music** streams with real-time beat prediction and Tap-BPM fallback.
- **Audio-Reactive 3D Worlds** — **5 distinct maps**, **4 procedural vehicles**, **6 neon palettes**, HDR `RGBA16F` Bloom + ACES tonemapping, and **Low / Medium / High** scaling up to **120 Hz**.
- **Built for Tight Sync** — Low-latency **Google Oboe** audio clock, interactive `-200 ms` to `+200 ms` calibration, and crisp Android haptic feedback.
- **Play Your Way** — **4 race modes** (*Standard*, *Zen*, *Hardcore*, *Cinematic*) with **Swipe**, **Split-Tap**, **Direct 3-Lane Drag Bar**, keyboard, and gamepad controls.

---

## Quick Start

**Download a prebuilt APK:** grab the latest artifact from the [**Actions**](https://github.com/moansari1234/neon-velocity/actions/workflows/build-apk.yml) tab on every push.

**Or build & install locally:**

```bash
./gradlew assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

---

## Documentation

| Document | Contents |
| :--- | :--- |
| **[`docs/INFO.md`](docs/INFO.md)** | Architecture, audio/rendering pipelines, tech stack, repository tree, build/test commands, and CI details |
| **[`HANDOFF.md`](HANDOFF.md)** | Complete design specification, physics/scoring formulas, and QA invariants |
