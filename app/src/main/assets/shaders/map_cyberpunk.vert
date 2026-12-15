#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in float aEmissiveMask;
layout(location = 4) in vec4 aInstPosScale;
layout(location = 5) in vec4 aInstColor;
layout(location = 6) in vec4 aInstExtra;

layout(std140) uniform SceneUniforms {
    mat4 uViewProj;
    vec4 uTrackParams;     // x: uCarZ, y: uTrackCurveX, z: uTrackCurveY, w: uTrackWaveAmp
    vec4 uTimeParams;      // x: uTrackPhase, y: uScrollZ, z: uTime, w: uBassPulse
    vec4 uPrimaryColor;
    vec4 uSecondaryColor;
    vec4 uCameraPos;       // xyz: pos, w: aspectRatio
    vec4 uEffectParams;    // x: overdrive, y: hitFlash, z: invulnAlpha, w: smoothEnergy
};

layout(std140) uniform SpectrumUniforms {
    vec4 uFftBands[8];
    vec4 uAudioStats;      // x: subBass, y: bass, z: mid, w: high
    vec4 uMapState;        // x: mapId, y: bpm, z: beatPhase, w: corridorSpanZ
};

uniform float uDrawMode;

out vec3 vLocalPos;
out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUv;
out float vEmissiveMask;
out float vDrawMode;
out float vFftLevel;
out vec4 vInstColor;
out vec4 vInstExtra;
out float vLocalZ;

float sampleFftBand(int idx) {
    int i = clamp(idx, 0, 31);
    int vi = i / 4;
    int ci = i - vi * 4;
    vec4 v = uFftBands[0];
    if (vi == 1) { v = uFftBands[1]; }
    else if (vi == 2) { v = uFftBands[2]; }
    else if (vi == 3) { v = uFftBands[3]; }
    else if (vi == 4) { v = uFftBands[4]; }
    else if (vi == 5) { v = uFftBands[5]; }
    else if (vi == 6) { v = uFftBands[6]; }
    else if (vi == 7) { v = uFftBands[7]; }

    float res = v.w;
    if (ci == 0) { res = v.x; }
    else if (ci == 1) { res = v.y; }
    else if (ci == 2) { res = v.z; }
    return res;
}

vec3 rotateY(vec3 v, float angle) {
    float c = cos(angle);
    float s = sin(angle);
    return vec3(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
}

vec3 safeNormalize(vec3 v) {
    float l = length(v);
    return (l > 1e-5) ? (v / l) : vec3(0.0, 1.0, 0.0);
}

vec3 applyTrackCurve(vec3 worldPos) {
    float dz = max(0.0, -(worldPos.z - uTrackParams.x));
    float dzNorm = dz * 0.01;
    worldPos.x += uTrackParams.y * dzNorm * dzNorm * 8.0;
    worldPos.y += uTrackParams.z * dzNorm * dzNorm * 4.5
                + sin(dz * 0.035 + uTimeParams.x) * uTrackParams.w;
    return worldPos;
}

void main() {
    vec3 localPos = aPos;
    vec3 worldPos = aPos;
    vec3 worldNormal = safeNormalize(aNormal);
    float fftLevel = uTimeParams.w;
    vec4 instColor = vec4(1.0, 1.0, 1.0, 1.0);
    vec4 instExtra = vec4(0.0, 0.0, 0.0, 0.0);

    if (uDrawMode < 0.5) {
        // Backdrop: Distant cyber skyline silhouettes at z = -208
        int band = clamp(int(floor(aUv.x * 32.0)), 0, 31);
        float amp = sampleFftBand(band);
        fftLevel = clamp(max(amp, 0.25 + 0.12 * uAudioStats.y), 0.0, 1.0);
        worldPos = localPos;
    } else if (uDrawMode < 1.5) {
        // Secondary: Horizon cyber laser pylons & laser fins at z = -188
        int band = clamp(int(floor(aUv.x * 32.0)), 0, 31);
        float amp = sampleFftBand(band);
        fftLevel = clamp(max(amp, 0.22 + 0.35 * uAudioStats.w), 0.0, 1.0);
        if (aEmissiveMask > 1.45 && aEmissiveMask < 1.62) {
            float finScale = 0.35 + 0.85 * fftLevel + 0.25 * uAudioStats.y;
            localPos.y = -6.0 + aUv.y * 42.0 * finScale;
        }
        worldPos = localPos;
    } else {
        // Instanced corridor props (uDrawMode = 2.0 skyscrapers, 3.0 overhead highway arches)
        float span = max(1.0, uMapState.w);
        float wrappedZ = 12.0 - mod(aInstPosScale.z - uTimeParams.y, span);
        vec3 anchor = vec3(aInstPosScale.x, aInstPosScale.y, wrappedZ);

        int band = clamp(int(floor(aInstExtra.y + 0.5)), 0, 31);
        float amp = sampleFftBand(band);
        float idle = 0.18 + 0.09 * sin(uTimeParams.z * 1.9 + aInstExtra.z);
        fftLevel = clamp(max(amp, idle), 0.0, 1.0);
        instColor = aInstColor;
        instExtra = aInstExtra;

        vec3 scaled = localPos * aInstPosScale.w;
        vec3 rotated = rotateY(scaled, aInstExtra.x);
        worldPos = anchor + rotated;
        worldNormal = safeNormalize(rotateY(aNormal, aInstExtra.x));
    }

    vLocalZ = worldPos.z;
    vec3 bentPos = applyTrackCurve(worldPos);

    vLocalPos = localPos;
    vWorldPos = bentPos;
    vNormal = worldNormal;
    vUv = aUv;
    vEmissiveMask = aEmissiveMask;
    vDrawMode = uDrawMode;
    vFftLevel = fftLevel;
    vInstColor = instColor;
    vInstExtra = instExtra;

    gl_Position = uViewProj * vec4(bentPos, 1.0);
}
