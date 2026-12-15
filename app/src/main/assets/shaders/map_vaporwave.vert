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
out vec2 vGridUv;
out float vEmissiveMask;
out float vDrawMode;
out float vFftLevel;
out float vWaveCrest;
out float vMonoId;
out vec4 vInstColor;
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

vec3 rotateX(vec3 v, float angle) {
    float c = cos(angle);
    float s = sin(angle);
    return vec3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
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
    vec2 gridUv = aUv;
    float fftLevel = uAudioStats.z;
    float waveCrest = 0.5;
    float monoId = 0.0;
    vec4 instColor = vec4(1.0, 1.0, 1.0, 1.0);

    if (uDrawMode < 0.5) {
        // Backdrop: High-density grid ocean rippling via multi-sine waves synced to uAudioStats.z (mid)
        float shoreMask = smoothstep(5.6, 13.5, abs(aPos.x));
        float zScroll = aPos.z - uTimeParams.y;
        float midAmp = 0.50 + 1.45 * uAudioStats.z + 0.45 * uTimeParams.w;
        float t = uTimeParams.z;

        float w1 = sin(aPos.x * 0.24 + t * 1.9);
        float w2 = cos(zScroll * 0.16 - t * 2.3 + aPos.x * 0.09);
        float w3 = sin(aPos.x * 0.18 - zScroll * 0.22 + t * 2.8);
        float waveH = (0.50 * w1 + 0.35 * w2 + 0.22 * w3) * midAmp * shoreMask;

        float dHx = (0.50 * 0.24 * cos(aPos.x * 0.24 + t * 1.9)
                   - 0.35 * 0.09 * sin(zScroll * 0.16 - t * 2.3 + aPos.x * 0.09)
                   + 0.22 * 0.18 * cos(aPos.x * 0.18 - zScroll * 0.22 + t * 2.8)) * midAmp * shoreMask;
        float dHz = (-0.35 * 0.16 * sin(zScroll * 0.16 - t * 2.3 + aPos.x * 0.09)
                   - 0.22 * 0.22 * cos(aPos.x * 0.18 - zScroll * 0.22 + t * 2.8)) * midAmp * shoreMask;

        localPos.y += waveH;
        worldPos = localPos;
        worldNormal = safeNormalize(vec3(-dHx, 1.0, -dHz));
        gridUv = vec2(aPos.x * 0.25, zScroll * 0.25);
        waveCrest = clamp((waveH / max(midAmp, 0.25)) * 0.5 + 0.5, 0.0, 1.0);
    } else if (uDrawMode < 1.5) {
        // Secondary: Giant floating wireframe geometric monoliths (0=Pyramid, 1=Torus, 2=Sphere)
        vec3 anchor = vec3(-36.0, 18.0, -142.0);
        float uOffset = 0.0;
        float spinRate = 0.42;
        float tiltX = 0.18;
        float orbitPhase = 0.0;
        if (aUv.x >= 50.0 && aUv.x < 150.0) {
            monoId = 1.0;
            anchor = vec3(38.0, 22.0, -162.0);
            uOffset = 100.0;
            spinRate = -0.35;
            tiltX = 0.34;
            orbitPhase = 2.1;
        } else if (aUv.x >= 150.0) {
            monoId = 2.0;
            anchor = vec3(14.0, 29.0, -168.0);
            uOffset = 200.0;
            spinRate = 0.28;
            tiltX = -0.22;
            orbitPhase = 4.2;
        }

        gridUv = vec2(aUv.x - uOffset, aUv.y);
        float pulseScale = 1.0 + 0.08 * uAudioStats.z + 0.05 * uTimeParams.w;
        vec3 rel = (aPos - anchor) * pulseScale;
        float t = uTimeParams.z;
        rel = rotateX(rotateY(rel, t * spinRate + orbitPhase), sin(t * 0.5 + orbitPhase) * tiltX);

        vec3 orbitShift = vec3(
            sin(t * 0.38 + orbitPhase) * 7.5,
            cos(t * 0.55 + orbitPhase) * 3.8 + uAudioStats.z * 2.2,
            sin(t * 0.32 + orbitPhase * 1.3) * 5.0
        );
        worldPos = anchor + orbitShift + rel;
        worldNormal = safeNormalize(rotateX(rotateY(aNormal, t * spinRate + orbitPhase),
                                            sin(t * 0.5 + orbitPhase) * tiltX));
        fftLevel = uAudioStats.z;
    } else {
        // Corridor Prop: Floating wireframe geometric monolith buoys
        float span = max(1.0, uMapState.w);
        float wrappedZ = 12.0 - mod(aInstPosScale.z - uTimeParams.y, span);
        float bob = sin(uTimeParams.z * 2.2 + aInstExtra.z) * (0.35 + 0.45 * uAudioStats.z);
        vec3 anchor = vec3(aInstPosScale.x, aInstPosScale.y + bob, wrappedZ);

        int band = clamp(int(floor(aInstExtra.y + 0.5)), 0, 31);
        fftLevel = sampleFftBand(band);
        instColor = aInstColor;

        float yaw = aInstExtra.x + uTimeParams.z * 0.72;
        vec3 scaled = localPos * aInstPosScale.w;
        worldPos = anchor + rotateY(scaled, yaw);
        worldNormal = safeNormalize(rotateY(aNormal, yaw));
    }

    vLocalZ = worldPos.z;
    vec3 bentPos = applyTrackCurve(worldPos);

    vLocalPos = localPos;
    vWorldPos = bentPos;
    vNormal = worldNormal;
    vGridUv = gridUv;
    vEmissiveMask = aEmissiveMask;
    vDrawMode = uDrawMode;
    vFftLevel = fftLevel;
    vWaveCrest = waveCrest;
    vMonoId = monoId;
    vInstColor = instColor;

    gl_Position = uViewProj * vec4(bentPos, 1.0);
}
