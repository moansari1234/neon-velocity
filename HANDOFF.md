# HANDOFF.md — NEON VELOCITY (Android C++ Synthwave Rhythm Racer)

## 0. Antigravity Agent Operating Instructions
- **Execution Mode:** Build incrementally following **Section 11 (Phased Roadmap)**. Do NOT attempt to scaffold all 7 phases in one shot. Complete a phase, run its verification gate (`./gradlew assembleDebug` + host C++ unit tests), fix all warnings/errors, then proceed.
- **No Stubs / No Placeholders:** Every shader, procedural mesh, audio decoder, JNI bridge, UI screen, and progression calculation must be genuinely functional.
- **Architecture Rule:** Keep >=90% of game logic, rendering, audio DSP, UI, and persistence inside C++20 (`app/src/main/cpp/`). Use Kotlin (`app/src/main/java/`) strictly as a thin Android OS bridge (GameActivity host, Storage Access Framework file picker, YouTube WebView PiP, MediaProjection AudioCapture, and runtime permissions).
- **Performance Budget:** Locked 60 FPS minimum (target 90/120 Hz where supported) on mid-range Android GPUs (Adreno 618 / Mali-G57). Zero heap allocations (`new`/`malloc`/`std::vector` resizing) inside the per-frame render or audio callback loops.

---

## 1. Tech Stack & Android Build Specification

### 1.1 Target Platform & Toolchain
- **Language:** C++20 (`-std=c++20 -O2 -fno-exceptions` or exceptions enabled only at JSON/IO boundaries), Kotlin 2.0+ (thin Android host).
- **Android SDK:** `compileSdk = 35`, `targetSdk = 35`, `minSdk = 26` (Android 8.0+; `AudioPlaybackCapture` gated at `API >= 29`).
- **NDK & Build:** Android NDK r27+, CMake 3.22+, Ninja, AGP 8.7+.
- **ABIs:** `arm64-v8a`, `armeabi-v7a`, `x86_64` (for Android Emulator testing).

### 1.2 Core Libraries (Fetch via CMake `FetchContent` or Gradle Prefab)
| Component | Library | Integration |
| :--- | :--- | :--- |
| App Lifecycle & Input | **AGDK `GameActivity`** (`androidx.games:games-activity`) | Gradle Prefab |
| Low-Latency Audio | **Google Oboe** (`com.google.oboe:oboe`) | Gradle Prefab |
| Graphics API | **OpenGL ES 3.0** (`GLESv3`, `EGL`) | Android NDK Built-in |
| Math | **GLM** (`glm/glm.hpp`) | CMake `FetchContent` |
| FFT / DSP | **KissFFT** (MIT, float real-FFT `kiss_fftr`) | CMake `FetchContent` |
| Audio Decoding | **dr_libs** (`dr_mp3.h`, `dr_wav.h`) + **`stb_vorbis.c`** | Header-only in `third_party/` |
| UI & HUD | **Dear ImGui** (docking/core + custom GLES3 + GameActivity touch backend) | CMake `FetchContent` |
| Serialization | **nlohmann/json** (`nlohmann/json.hpp`) | CMake `FetchContent` |
| Unit Testing (Host) | **Catch2** or **GoogleTest** (runs DSP/Progression/BeatMap tests on desktop) | CMake optional target |

---

## 2. Repository Directory Structure

```text
NeonVelocity/
├── AGENTS.md                        # Persistent Antigravity rules
├── HANDOFF.md                       # This specification
├── settings.gradle.kts
├── build.gradle.kts
└── app/
    ├── build.gradle.kts             # Prefab enabled, externalNativeBuild -> CMakeLists.txt
    ├── src/main/
    │   ├── AndroidManifest.xml      # Permissions, MediaProjection FGS, landscape lock
    │   ├── assets/
    │   │   ├── fonts/               # Orbitron-Bold.ttf, Rajdhani-SemiBold.ttf (bundled or fallback)
    │   │   └── shaders/             # GLSL ES 3.00 (.vert / .frag)
    │   ├── java/com/neonvelocity/game/
    │   │   ├── MainActivity.kt              # Extends GameActivity; hosts JNI bridge
    │   │   ├── LocalAudioPicker.kt          # Android SAF (ACTION_OPEN_DOCUMENT) -> fd/temp copy
    │   │   ├── YouTubePlayerOverlay.kt      # Compliant >=200x200dp PiP WebView + IFrame JS bridge
    │   │   ├── AudioCaptureService.kt       # ForegroundService (mediaProjection) + AudioRecord
    │   │   └── AudioCaptureManager.kt       # MediaProjection consent + Visualizer fallback
    │   └── cpp/
    │       ├── CMakeLists.txt
    │       ├── core/
    │       │   ├── Engine.hpp/.cpp          # Fixed-step sim (120Hz) + interpolated render loop
    │       │   ├── GameState.hpp            # Screen enum & state machine
    │       │   ├── InputManager.hpp/.cpp    # Touch (Swipe/Tap/Drag), Key/Gamepad events
    │       │   ├── Time.hpp                 # Monotonic clock + audio clock sync
    │       │   └── SpscRingBuffer.hpp       # Lock-free audio/FFT ring buffer (power-of-2)
    │       ├── jni/
    │       │   └── AndroidBridge.hpp/.cpp   # JNI exports & callbacks into Kotlin
    │       ├── audio/
    │       │   ├── AudioEngine.hpp/.cpp     # Oboe playback stream + master audio clock
    │       │   ├── AudioDecoder.hpp/.cpp    # MP3/WAV/OGG -> stereo float PCM 44.1kHz
    │       │   ├── SynthTrackGenerator.hpp/.cpp # 5 built-in deterministic synthwave tracks
    │       │   ├── FFTProcessor.hpp/.cpp    # 1024-pt Hann window KissFFT + 32-band log equalizer
    │       │   ├── OfflineBeatAnalyzer.hpp/.cpp # Spectral flux onset + BPM + BeatMap builder
    │       │   ├── LiveBeatPredictor.hpp/.cpp   # Real-time autocorrelation BPM + phase lock
    │       │   └── BeatMap.hpp              # BeatEvent, ObstacleEvent, RoadSection structs
    │       ├── render/
    │       │   ├── Renderer.hpp/.cpp        # GLES3 pipeline, MRT Bloom, ACES tonemap
    │       │   ├── Shader.hpp/.cpp          # Compilation, caching, uniform helpers
    │       │   ├── Mesh.hpp/.cpp            # VAO/VBO/EBO + instanced buffer support
    │       │   ├── ProceduralMeshBuilder.hpp/.cpp # 4 Vehicles + 5 Map prop sets + Road mesh
    │       │   ├── ParticleSystem.hpp/.cpp  # Pool of 512 GPU-instanced sparks/orb bursts/trails
    │       │   └── Camera.hpp/.cpp          # Dynamic FOV, roll tilt, hit shake, Cinematic splines
    │       ├── gameplay/
    │       │   ├── RaceSession.hpp/.cpp     # Active race simulation, spawning, scoring
    │       │   ├── VehicleController.hpp/.cpp # 3-lane spring physics, banking, Overdrive
    │       │   ├── TrackGenerator.hpp/.cpp  # Dynamic curvature/elevation driven by song energy
    │       │   ├── RaceMode.hpp             # Standard, Zen, Hardcore, Cinematic definitions
    │       │   └── Catalog.hpp/.cpp         # Vehicles, Maps, Palettes static definitions
    │       ├── progression/
    │       │   ├── ProgressionSystem.hpp/.cpp # XP, Credits, Rank math, Unlock validation
    │       │   └── SaveManager.hpp/.cpp     # Atomic profile.json persistence + BeatMap cache
    │       └── ui/
    │           ├── UIManager.hpp/.cpp       # ImGui synthwave theme + screen router
    │           └── screens/                 # 1 file per screen (Title, Menu, MusicHub, Garage,
    │                                        # MapMode, Settings, HUD, Pause, Results)
    └── src/test/cpp/                        # Desktop Catch2 tests for DSP, BeatMap, Progression
3. Dual Audio & Beat-Sync Architecture (Solving Look-Ahead)
3.1 Built-in Procedural Synthwave Tracks (SynthTrackGenerator)
On first launch (or on-demand in a background worker thread), synthesize 5 distinct, zero-dependency stereo PCM tracks (44100 Hz, float32, cached as .wav in app internal cache dir) using oscillators (sawtooth, square, sub-sine), low-pass filters, ADSR envelopes, noise snare, and punchy pitch-swept kicks:
"Neon Horizon" — 108 BPM, 135s, A Minor (Introductory chill outrun, steady 4-on-the-floor).
"Cyber Drift" — 122 BPM, 150s, D Minor (Driving bassline, bright arpeggios).
"Chrome Pulse" — 128 BPM, 160s, F Minor (Electro-synth, dramatic breakdowns & drops).
"Vapor Grid" — 114 BPM, 145s, C Minor (Syncopated snare, lush chords, wavy terrain).
"Overclocked" — 138 BPM, 170s, E Minor (Dark synth / Darksynth intensity test).
3.2 Pipeline A — Offline Analysis (Built-in & Local MP3/WAV/OGG)
File Access: Kotlin LocalAudioPicker opens Android SAF (Intent.ACTION_OPEN_DOCUMENT, MIME audio/*), resolves display name/duration, and streams bytes into app cache or passes a POSIX fd via JNI to AudioDecoder.
Decode: Decode entire file to interleaved float32 PCM (downmixed to mono for analysis, stereo kept for Oboe playback, resampled to 44,100 Hz if needed).
Spectral Analysis (OfflineBeatAnalyzer):
Window: N = 1024, Hop size: H = 512 (~11.6 ms resolution), Hann window.
Compute frequency bands per frame:
subBass (20–90 Hz), bass (90–250 Hz), mid (250–2000 Hz), high (2000–8000 Hz).
Spectral Flux: 
S
F
[
t
]
=
∑
k
max
⁡
(
0
,
∣
X
t
[
k
]
∣
−
∣
X
t
−
1
[
k
]
∣
)
SF[t]=∑ 
k
​
 max(0,∣X 
t
​
 [k]∣−∣X 
t−1
​
 [k]∣)
 computed separately for Bass Flux (drives road pulse + obstacles) and Full/Mid-High Flux (drives collectible Beat Orbs).
Adaptive Thresholding: Moving median/mean over 
±
15
±15
 frames (
≈
350
 ms
≈350 ms
) scaled by sensitivity constant 
λ
=
1.45
λ=1.45
, with minimum inter-onset refractory period of 160 ms (Standard/Zen) or 115 ms (Hardcore).
BPM & Energy Curve: Autocorrelate bass flux across lag range corresponding to 75–175 BPM; compute 2-second smoothed RMS energy curve 
E
(
t
)
∈
[
0
,
1
]
E(t)∈[0,1]
 to drive song sections (INTRO, BUILD, DROP, BREAKDOWN).
BeatMap Generation & Caching:
Assign lanes (0, 1, 2) using musically coherent patterns:
Max jump between consecutive beats separated by < 280 ms is 1 lane (prevents unfair teleport requirements).
Runs of 3–6 orbs follow rising/falling melodic centroid direction (higher spectral centroid nudges right, lower nudges left).
Obstacles spawn strictly in non-orb lanes on heavy bass hits, with a guaranteed open lane always present (safeLane invariant—never block all 3 lanes simultaneously or create an unnavigable wall within 300 ms).
Cache resulting BeatMap keyed by SHA-256 / file-size+name hash in cacheDir/beatmaps/<hash>.json so replays load instantaneously (<20 ms).
Exact Look-Ahead Spawning:
Master clock: t_audio = oboeStreamTime + userCalibrationOffsetSec.
Each event spawns at road depth 
Z
spawn
=
v
effective
×
T
lookahead
Z 
spawn
​
 =v 
effective
​
 ×T 
lookahead
​
 
 when t_audio >= event.time - T_lookahead (where T_lookahead = 2.2s).
Because each orb's Z position is anchored directly to (event.time - t_audio) * currentScrollRate (integrated accurately along the track distance curve), orbs cross the car's bumper plane 
Z
=
0
Z=0
 at exact millisecond beat alignment.
3.3 Pipeline B — YouTube Music Integration (Compliant Android Architecture)
UI / Player Host (YouTubePlayerOverlay.kt):
Users can paste any YouTube URL (youtube.com/watch?v=..., youtu.be/..., music.youtube.com/...) or browse/search via an in-app WebView modal.
During gameplay, dock the WebView running the official YouTube IFrame Player API cleanly in the top-right corner at exact minimum compliant dimensions (200dp x 112dp or 200dp x 200dp toggleable, always unobstructed, zero overlay on top of video) with JS callbacks bridged via @JavascriptInterface for onStateChange(PLAYING/PAUSED/ENDED), onDuration(sec), onCurrentTime(sec).
Important Android WebView Fix: Load the IFrame HTML with baseUrl = "https://www.youtube-nocookie.com" (or "https://neonvelocity.local" with proper Referer header handling per YouTube embed rules) to prevent Error 150/153 local-origin blocks.
Live Audio Capture (AudioCaptureService.kt):
AndroidManifest Requirements: Declare FOREGROUND_SERVICE, FOREGROUND_SERVICE_MEDIA_PROJECTION, RECORD_AUDIO (optional fallback). Declare <service android:name=".AudioCaptureService" android:foregroundServiceType="mediaProjection" />.
Android 14+ Safe Lifecycle: Request MediaProjectionManager.createScreenCaptureIntent() -> inside ActivityResult, start AudioCaptureService as a foreground service FIRST -> then call getMediaProjection() -> configure AudioPlaybackCaptureConfiguration matching USAGE_MEDIA -> read PCM via AudioRecord (44100 Hz, mono, 16-bit) on a dedicated high-priority thread -> push to C++ via JNI (nativePushLiveAudioPcm(shortArray, count) into SpscRingBuffer).
Fallback 1 (No Capture Permission / OEM Silence): If MediaProjection is declined or returns zeroed buffers for >2.0s (known issue on certain OEM ROMs), automatically fall back to Tap-BPM / Preset BPM Sync Mode (user taps 4 beats on screen or selects a BPM slider 90–160 BPM synced to YouTube getCurrentTime()).
Live Beat Prediction (LiveBeatPredictor.cpp):
Runs 1024-pt FFT on incoming ring buffer at ~60 Hz -> updates 32-band visual equalizer immediately.
Maintains a rolling 6-second spectral-flux history buffer -> runs real-time tempo autocorrelation every 0.5s to lock onto liveBpm and beat phase 
ϕ
ϕ
.
Predictive Spawning: Schedules orbs/obstacles T_lookahead = 2.2s into the future on predicted beat timestamps 
t
k
=
t
phase
+
k
⋅
60
liveBpm
t 
k
​
 =t 
phase
​
 +k⋅ 
liveBpm
60
​
 
, dynamically modulating spawn density and track speed from smoothed live RMS energy.
3.4 Audio Latency Calibration
Settings screen includes an interactive Audio Calibration Tool (-200 ms to +200 ms, 5 ms steps): plays a 120 BPM metronome click via Oboe while an orb slides into a target line; tapping on beat computes the user's average offset automatically (crucial for Bluetooth headphones on Android!).
4. 3D Rendering & Visual Pipeline (OpenGL ES 3.0)
4.1 Render Passes (Every Frame)
Scene Pass (MRT Framebuffer — GL_RGBA16F):
Attachment 0 (uSceneColor): Full lit 3D scene.
Attachment 1 (uEmissiveColor): High-intensity neon emissive mask (emissiveStrength > 1.0, zero background bleed).
Render order: Procedural Skybox/Horizon Sun -> Audio-Reactive Background Props (Instanced) -> Curved 3-Lane Highway -> Beat Orbs & Obstacles (Instanced) -> Player Vehicle + Wheel Light Trails -> Additive Particles.
Bloom Pass (Ping-Pong Downsampled FBOs):
Quarter-res (W/4 x H/4) bright extraction + 2-iteration separable 9-tap Gaussian blur (1 iteration on Low graphics preset, disabled on Ultra-Low).
Composite Post-Process Pass (Default Screen FBO):
Additive bloom blend (scene + bloom * uBloomIntensity), ACES Filmic Tone Mapping, subtle vignette, radial speed lines + slight RGB chromatic aberration (±0.004 UV) scaled by uOverdriveFactor and collision hit-flash.
UI Pass:
Dear ImGui renders crisp vector-styled neon HUD / menus directly onto the default framebuffer on top of the 3D scene.
4.2 Signature Curved-Horizon Vertex Bending (Music Racer Feel)
Apply unified world-space bending in the vertex shader of the road, orbs, obstacles, and roadside props so the entire highway curves horizontally and crests hills organically with the music:
Glsl
// Shared Uniform Buffer (UBO binding = 0)
float dz = max(0.0, -(worldPos.z - uCarZ)); // Distance ahead along -Z
float dzNorm = dz * 0.01;
worldPos.x += uTrackCurveX * dzNorm * dzNorm * 8.0;
worldPos.y += uTrackCurveY * dzNorm * dzNorm * 4.5
            + sin(dz * 0.035 + uTrackPhase) * uTrackWaveAmp;
uTrackCurveX interpolates smoothly between [-1.0, +1.0] driven by song phrase changes (every 8 or 16 bars).
uTrackCurveY rises gently during build-ups and drops steeply on bass drops for exhilarating roller-coaster feel.
4.3 Procedural Mesh Generation (ProceduralMeshBuilder.cpp)
Vertex format (struct Vertex { vec3 pos; vec3 normal; vec2 uv; float emissiveMask; };):
Road Ribbon: 3 lanes (laneWidth = 3.2f, total width 9.6f + 0.6f glowing side rails), 120 longitudinal segments spanning Z = +12.0 to Z = -220.0. Fragment shader renders crisp anti-aliased neon grid lines (fwidth() derivative AA so there is zero moiré shimmering on mobile screens), lane dividers, and bass-pulsing chevrons.
Collectible Beat Orbs: Low-poly icosahedron/octahedron diamond (20–40 tris), spinning on Y-axis, inner bright white core + outer pulsing neon aura.
Obstacles: Sharp glowing red/amber triangular prism barriers or chevron energy gates spanning 1 lane (width = 2.6f, height = 1.6f), rendered with distinct silhouette & warning color so players distinguish orbs vs. barriers instantaneously in peripheral vision.
4 Procedural Vehicles (each ~350–700 tris with distinct silhouettes, separate wheel meshes for rotation, and dedicated emissiveMask = 1.0 strips for tail lights, underglow, trim edges):
Vector-84 (Retro Supercar): Iconic wedge coupe (Countach/DeLorean inspired), louvered rear window, full-width horizontal neon light bar, pop-up headlight slits.
Apex V8 (Cyber Muscle): Wide aggressive fenders, exposed glowing intake blower on hood, twin vertical thruster exhausts.
Pulse-X (Hoverbike): Sleek monocoque neon light-cycle, hovering plasma glow rings instead of wheels, sharp forward canopy, steeper banking angle (±28°).
Hyperion GT (Neon Hypercar): Low sculpted teardrop cockpit, active split rear wing that elevates during Overdrive, glowing hexagonal wheel rims, triple tail-light blades.
5. Gameplay Mechanics, Physics & Controls
5.1 Core Movement Constants
Lanes: 0 (Left: x = -3.2f), 1 (Center: x = 0.0f), 2 (Right: x = +3.2f).
Lane Transition Physics: Critically damped spring (stiffness = 260.0f, damping = 28.0f) -> reaches target lane cleanly in ~110 ms with zero sluggishness.
Visual Banking & Pitch: Roll angle 
θ
roll
=
clamp
(
−
v
x
⋅
1.6
∘
,
−
18
∘
,
+
18
∘
)
θ 
roll
​
 =clamp(−v 
x
​
 ⋅1.6 
∘
 ,−18 
∘
 ,+18 
∘
 )
 (±28° for Hoverbike); slight pitch-up on Overdrive boost.
Dynamic Speed & Camera:
Base speed: 48.0 u/s (scaled by Race Mode).
Effective visual speed: 
v
(
t
)
=
v
base
⋅
M
mode
⋅
(
1.0
+
0.45
⋅
E
smooth
(
t
)
+
0.15
⋅
overdrive
)
v(t)=v 
base
​
 ⋅M 
mode
​
 ⋅(1.0+0.45⋅E 
smooth
​
 (t)+0.15⋅overdrive)
.
Camera FOV: smoothly lerps between 62° (calm) and 84° (drop + Overdrive).
5.2 Collision, Timing, Combos & Overdrive
Orb Collection Window: Player lane matches orb lane AND 
∣
z
orb
−
z
car
∣
≤
hitRadius
∣z 
orb
​
 −z 
car
​
 ∣≤hitRadius
 (corresponds to ±55 ms PERFECT, ±110 ms GOOD; widened by +15% magnetic pull during Overdrive).
Scoring:
PERFECT = 100 pts, GOOD = 60 pts.
Combo Multiplier:
Streak 0–9 -> 1x
Streak 10–24 -> 2x
Streak 25–49 -> 4x
Streak 50+ -> 8x
Overdrive State: Activates automatically at 30 consecutive beats (or persists while streak 
≥
30
≥30
): grants +50% score bonus (effective 12x at 50+ streak), rainbow/palette-shift road glow, wider FOV, active vehicle wing/trail flare, and subtle chromatic aberration.
Obstacle Collision:
Resets streak & Overdrive, triggers 220 ms damped camera shake, bursts 36 neon sparks, plays synthesized crunch SFX via Oboe, grants 1.0s brief invulnerability flicker, and reduces Shield Energy per Race Mode rules.
5.3 Selectable Race Modes (RaceMode.hpp)
Mode	Speed Mult	Obstacle Density	Shield / Fail Rule	Credit & XP Mult
Standard	1.00x	100%	100% Shield; -25% per hit, +2% regen per orb; 0% = DNF (keeps 50% earned credits)	1.00x
Zen	0.85x	0% (Orbs only)	No fail, relaxed audiovisual cruising	0.65x
Hardcore	1.25x	135%	1-Hit Shield (recharges after 40 clean beats); intense narrow hit window (-15%)	1.50x
Cinematic	0.95x	0% (Auto-pilot)	AI auto-collects beats while camera cycles dramatic low/orbit/chase angles; minimal HUD	0.25x (capped 1x/song)
5.4 Mobile & External Controls (InputManager.cpp)
User selects their preferred touch scheme in Settings (with live preview):
Swipe (Default): Horizontal drag > 36 dp within 220 ms shifts 1 lane left/right immediately on threshold crossing (no waiting for finger lift!).
Split-Screen Tap: Tap left half = shift left; tap right half = shift right (with subtle invisible edge zones leaving pause button clean).
Direct 3-Lane Drag Bar: Sliding thumb across bottom 30% of screen directly maps X position to Lanes 0 / 1 / 2 with tactile snap feel.
Hardware Support: A/D, Left/Right Arrow keys, Esc/Back to Pause, and Gamepad D-Pad / Left Stick via GameActivity input buffers.
6. Content Catalog: Maps (5), Vehicles (4), Palettes (6)
6.1 Selectable Maps (Audio-Reactive 3D Worlds)
Outrun Sunset Highway (Unlocked by default)
Segmented glowing retro sun on horizon (pulsing scale with sub-bass), wireframe synthwave mountains scrolling along edges, 32-band horizon equalizer silhouettes, neon palm trees flashing past.
Cyberpunk Metropolis (Unlock: 1,200 Credits)
Towering dark skyscrapers lining both sides with procedurally lit emissive window grids whose vertical height acts as live 32-band FFT spectrum analyzers; overhead glowing highway arches.
Vaporwave Ocean Grid (Unlock: 2,200 Credits)
Reflective glowing cyan/pink grid ocean rippling via vertex sine waves synced to mid frequencies; giant floating wireframe geometric monoliths (pyramids, toruses, spheres) orbiting the horizon.
Neon Hyperspace Tunnel (Unlock: 3,500 Credits)
Enclosed octagonal/hexagonal glowing rib-tunnel wrapping around the highway; ribs pulse in sequential waves down the tunnel on every beat drop; high sense of speed.
Orbital Space Ring (Unlock: 5,000 Credits)
Elevated transparent glass/neon road suspended in deep starfield space; giant ringed synth planet in the skybox; rotating orbital rings surrounding the track reacting to stereo frequency energy.
6.2 Neon Color Palettes (6 Themes usable across Cars & Maps)
Outrun Classic (Hot Magenta #FF007F + Electric Cyan #00F0FF) — Default
Solar Flare (Sunset Orange #FF5E00 + Laser Gold #FFD500) — 400 Credits
Matrix Pulse (Acid Green #00FF66 + Deep Emerald #005522) — 600 Credits
Ultraviolet (Electric Violet #9D00FF + Ice Blue #38B6FF) — 800 Credits
Crimson Overdrive (Blood Neon #FF0033 + Stark White #F0F8FF) — 1,000 Credits
Prismatic Synth (Slowly cycling HSV rainbow synced to BPM) — 2,000 Credits (Prestige)
6.3 Vehicle Roster & Cosmetic Customization
Vehicle	Unlock Cost	Paint / Trim / Rim / Trail Slots	Visual Identity
Vector-84	Free (Starter)	Primary Body, Neon Trim, Wheel Glow, Trail Color	Classic 80s wedge supercar
Apex V8	1,500 Credits	Primary Body, Neon Trim, Blower Glow, Trail Color	Cyber muscle car
Pulse-X	3,000 Credits	Chassis, Plasma Ring, Canopy Glow, Light Ribbon	Futuristic leaning hoverbike
Hyperion GT	4,800 Credits	Primary Body, Active Wing Accent, Hex Rims, Dual Trail	Endgame neon hypercar
(Note: All vehicles share identical fair competitive lane-speed physics so unlocks are thrilling prestige/style rewards rather than pay-to-win stats.)
7. Balanced Progression Economy & Persistence
7.1 Anti-Grind, Anti-Exploit Reward Math (ProgressionSystem.cpp)
Designed so an average 3-minute song in Standard mode yields ~350–450 Beat Credits and ~300–400 XP, allowing players to unlock a new Palette every 1–2 songs and a new Vehicle or Map every 3–6 songs (~12–20 min of play):
Duration Scale: 
D
=
clamp
(
songPlayedSec
/
180.0
,
0.15
,
2.0
)
D=clamp(songPlayedSec/180.0,0.15,2.0)
 (prevents farming 10-second clips while rewarding longer mixes fairly).
Accuracy Ratio: 
A
=
perfects
+
0.6
⋅
goods
max
⁡
(
1
,
totalOrbs
)
∈
[
0
,
1
]
A= 
max(1,totalOrbs)
perfects+0.6⋅goods
​
 ∈[0,1]
.
Performance Rank:
S+ (
A
≥
0.98
A≥0.98
, 0 hits): 1.35x
S (
A
≥
0.92
A≥0.92
): 1.20x
A (
A
≥
0.82
A≥0.82
): 1.10x
B (
A
≥
0.70
A≥0.70
): 1.00x
C (
A
≥
0.55
A≥0.55
): 0.90x
D (
A
<
0.55
A<0.55
): 0.75x
Credits Formula:
Credits
=
round
(
(
180
+
220
⋅
A
)
⋅
D
⋅
M
mode
⋅
M
rank
+
FirstClearBonus
)
Credits=round((180+220⋅A)⋅D⋅M 
mode
​
 ⋅M 
rank
​
 +FirstClearBonus)

(If DNF in Standard/Hardcore, multiply by 0.50 based on songPlayedSec so players are never left empty-handed.)
XP & Leveling:
XP
earned
=
round
(
Credits
⋅
0.85
)
XP 
earned
​
 =round(Credits⋅0.85)
.
Required XP for Level 
L
→
L
+
1
L→L+1
: 
XP
req
(
L
)
=
round
(
450
⋅
L
1.30
)
XP 
req
​
 (L)=round(450⋅L 
1.30
 )
.
Level-Up Bonus: Every Driver Level grants +250 Beat Credits bonus + unlocks a milestone title badge.
Fair Variety Bonus: Playing a track not played in the last 3 runs grants +15% "Fresh Track" bonus; First Clear of each built-in track grants +200 Credits.
7.2 Persistence (SaveManager.cpp)
Stored at <internalDataPath>/profile.json using atomic temp-file write + rename (profile.json.tmp -> profile.json) so app kills never corrupt saves.
Schema includes: schemaVersion, credits, xp, level, unlockedVehicles[], unlockedMaps[], unlockedPalettes[], equipped{vehicleId, mapId, paletteId, vehicleColors}, settings{controlScheme, latencyMs, masterVol, sfxVol, graphicsTier, showFps}, highScores{trackHash: {bestScore, bestRank, maxCombo, bestAccuracy}}, recentYouTubeUrls[] (max 15).
8. Complete UI/UX Screen Architecture (9 Screens)
All menus render over a live animated 3D background (your equipped car cruising smoothly down your equipped map with subtle idle neon glow) using custom-styled Dear ImGui (sharp chamfered neon borders, translucent dark glass panels #0A0B18CC, glowing accent headers, large touch-friendly targets >= 48dp height):
Title / Splash Screen: Animated neon logo pulsing to menu ambient synth pad + "TAP ANYWHERE TO DRIVE" + async initialization progress bar (generating/verifying built-in tracks).
Main Menu: Top bar shows Driver Level, XP bar, and Beat Credits. Clean vertical/grid neon cards: PLAY (goes to Music Hub), GARAGE, MAPS & MODES, SETTINGS.
Music Hub (3 Tabs):
Built-In: 5 procedural synthwave tracks showing BPM, duration, best score/rank badge, and instant preview clip.
Device Music: Big "Browse Local Music (MP3 / WAV / OGG)" button invoking Kotlin SAF picker + list of recently imported local tracks with cached BPM badges.
YouTube Mode: URL paste box, recent YT history list, quick "Browse YouTube" button, clear status pill showing Capture Mode (Live Audio Capture Ready vs. Tap-BPM Sync Fallback), and an explicit user-friendly consent prompt explaining Android audio capture.
3D Interactive Garage: Camera orbits/focuses smoothly on your vehicle on a glowing neon turntable. Touch-drag rotates the car 360°. Tabs for Vehicles (locked ones show Credit cost + instant Unlock button) and Paint & Neon (Primary, Trim, Rims, Trail color pickers + Palette presets).
Map & Mode Selector: Horizontal swipeable preview cards for all 5 Maps (selecting a map immediately updates the live 3D background!) + 4-way Race Mode toggle pills showing exact Speed/Shield/Reward multipliers + glowing START RACE button.
Settings Screen:
Controls: Swipe / Split-Tap / Direct Drag-Bar selector + Swipe Sensitivity slider.
Audio: Master Volume, SFX Volume, Interactive Audio Latency Calibration minigame (-200ms to +200ms).
Graphics: Low / Medium / High preset (toggles Bloom passes, MSAA, particle cap, target FPS 60/120), FPS Counter toggle.
Data: Reset Save Profile (double-confirmation modal).
Minimalist In-Game HUD:
Top-Left: Score + animated Combo Multiplier badge (x1..x8, pulses on beat, glows prismatic in Overdrive).
Top-Center: Slim glowing Song Progress Bar + Shield Energy bar (Standard/Hardcore) + Track Title.
Top-Right: Pause Button (||) (shifts cleanly left of the PiP player when YouTube Mode is active).
Center-Lower (Transient): Floating hit feedback (PERFECT, GOOD, OVERDRIVE!) fading cleanly without obstructing upcoming lane visibility.
Bottom (Optional): Subtle translucent lane-guide bar if Direct Drag control mode is enabled, or compact TAP BPM button if YouTube fallback mode is active.
Pause Overlay: Freezes simulation, pauses Oboe / YouTube player cleanly, dims background with Resume (triggers 3-2-1 visual countdown before unpausing audio so player regains bearings!), Restart, Quick Calibration tweak, and Quit to Menu.
Post-Race Summary Screen: Animated count-up for Final Score, Accuracy %, Max Streak, Perfect/Good/Miss breakdown, giant glowing Letter Rank (S+ to D), itemized Beat Credits & XP earned (with animated level-up celebration if crossed), PLAY AGAIN, CHANGE TRACK, and GARAGE buttons.
9. Android Manifest & JNI Contracts
9.1 Required AndroidManifest.xml Declarations
Screen orientation: android:screenOrientation="sensorLandscape" (or landscape with configChanges="orientation|screenSize|keyboardHidden"), immersive sticky fullscreen (hide nav & status bars).
OpenGL ES feature: <uses-feature android:glEsVersion="0x00030000" android:required="true" />.
Permissions: INTERNET, FOREGROUND_SERVICE, FOREGROUND_SERVICE_MEDIA_PROJECTION, RECORD_AUDIO (optional fallback).
9.2 Key JNI Signatures (AndroidBridge.cpp <-> MainActivity.kt)
Kotlin -> C++:
external fun nativeOnLocalAudioSelected(filePath: String, displayName: String)
external fun nativePushLiveAudioPcm(samples: ShortArray, sampleCount: Int, sampleRate: Int)
external fun nativeOnYouTubeStateChanged(state: Int, currentTimeSec: Float, durationSec: Float, title: String)
external fun nativeOnAudioCaptureStatus(active: Boolean, reason: String)
C++ -> Kotlin (via cached jmethodIDs):
openLocalAudioPicker()
openYouTubePlayer(videoIdOrUrl: String) / controlYouTubePlayer(action: String) (PLAY/PAUSE/SEEK/HIDE)
requestAudioCapturePermission() / stopAudioCapture()
triggerHapticFeedback(intensity: Int) (subtle crisp vibration on lane switch & crash!)
10. Non-Negotiable Quality Invariants (Tests & Guardrails)
Unblockable Highway Invariant: Unit test OfflineBeatAnalyzer & LiveBeatPredictor to verify that at no timestamp 
t
t
 do obstacles simultaneously occupy lanes {0, 1, 2} within a 300 ms window.
Audio-Visual Sync Invariant: Verify that for a synthetic 120 BPM click track (beat every 0.500s), OfflineBeatAnalyzer detects BPM within ±1.5 BPM and detects beat timestamps within ±20 ms.
Zero-Crash Lifecycle: Backgrounding (onPause), rotating, losing audio focus (phone call), or locking the screen must cleanly pause Oboe/YouTube, release/recreate EGL surfaces without GL context corruption, and resume to the Pause Screen.
Progression Sanity Test: Unit test ProgressionSystem across 0%, 50%, 95%, and 100% accuracy across all 4 modes and 10s / 180s / 600s durations—verify no negative numbers, no NaN, no short-clip exploit, and exact monotonic XP leveling.
11. Phased Implementation Roadmap (For Antigravity Execution)
Execute strictly one phase at a time. Do not begin Phase 
N
+
1
N+1
 until Phase 
N
N
's Verification Gate passes.
Phase 1 — Android NDK Skeleton & OpenGL ES 3.0 Core
Setup Gradle + CMake + GameActivity + GLM + Dear ImGui + nlohmann/json.
Render curved glowing 3-lane highway + test procedural car (Vector-84) + swipe/tap lane switching at 60 FPS with basic FPS overlay.
Gate: ./gradlew assembleDebug succeeds cleanly; APK launches on emulator/device showing smooth lane-switching car on glowing road.
Phase 2 — Audio Engine, Built-in Synthwave Tracks & Offline Beat Analyzer
Integrate Oboe, dr_libs/stb_vorbis, KissFFT.
Implement SynthTrackGenerator (5 tracks), FFTProcessor (32-band equalizer), OfflineBeatAnalyzer, and BeatMap caching.
Gate: Desktop Catch2 unit tests pass for 120 BPM sync accuracy and Unblockable Highway invariant; APK plays synthesized tracks cleanly via Oboe.
Phase 3 — Core Gameplay Loop, Modes & Post-Processing
Implement look-ahead spawning, hit detection (PERFECT/GOOD/MISS), combos, Overdrive, Shield energy, all 4 Race Modes, particles, wheel trails, dynamic FOV/shake, and MRT HDR Bloom + ACES tonemapping.
Gate: Full playable race on built-in tracks with beat-synced orbs/obstacles, Overdrive visuals, and zero frame drops.
Phase 4 — Procedural Content Roster (All 4 Vehicles, 5 Maps, 6 Palettes)
Complete ProceduralMeshBuilder for all 4 vehicles and 5 distinct audio-reactive map environments + 6 neon color palettes + dynamic phrase-based road curving/hills.
Gate: All 4 vehicles, 5 maps, and 6 palettes render accurately with distinct silhouettes, audio-reactive scenery, and zero shader compile warnings.
Phase 5 — Progression System, Persistence & All 9 UI Screens
Implement ProgressionSystem, atomic SaveManager, and all 9 custom-themed ImGui screens (Title, Main Menu, Music Hub, interactive 3D Garage, Map/Mode Picker, Settings + Calibration Minigame, HUD, Pause w/ 3-2-1 resume, Post-Race Summary).
Gate: Progression unit tests pass; end-to-end playthrough unlocks items and persists cleanly across app restarts.
Phase 6 — Android Local File Picker & YouTube Live Pipeline
Implement Kotlin LocalAudioPicker (SAF -> C++ decoder), YouTubePlayerOverlay (compliant PiP IFrame WebView), AudioCaptureService (Android 14+ MediaProjection FGS), LiveBeatPredictor, and Tap-BPM fallback.
Gate: Local MP3/WAV imports and generates playable BeatMaps; YouTube URL plays visibly in PiP and drives live reactive equalizers + predictive beat spawning (with graceful fallback when capture is declined).
Phase 7 — Polish, Lifecycle Hardening & Performance Audit
Verify Android lifecycle suspend/resume (EGL context recreation, Oboe stream restart), audio focus loss, haptics, Low/Med/High graphics scaling, and zero memory leaks.
Gate: ./gradlew assembleDebug + ./gradlew assembleRelease (unsigned) succeed; all unit tests pass; clean run through full QA checklist.