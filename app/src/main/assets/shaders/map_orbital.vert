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
    vec4 uEffectParams;    // x: uOverdriveFactor, y: uHitFlashFactor, z: uInvulnAlpha, w: uSmoothEnergy
};

layout(std140) uniform SpectrumUniforms {
    vec4 uFftBands[8];
    vec4 uAudioStats;      // x: subBass, y: bass, z: mid, w: high
    vec4 uMapState;        // x: mapId, y: bpm, z: beatPhase, w: corridorSpanZ
};

uniform float uDrawMode;   // 0.0=backdrop, 1.0=secondary, 2.0=corridorProp, 3.0=corridorAuxProp

out vec3 vLocalPos;
out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUv;
out float vEmissiveMask;
out vec4 vInstColor;
out float vBandEnergy;
out float vRingSpinPhase;

float sampleFftBand(int idx) {
    int b = clamp(idx, 0, 31);
    if (b == 0) return uFftBands[0].x;
    else if (b == 1) return uFftBands[0].y;
    else if (b == 2) return uFftBands[0].z;
    else if (b == 3) return uFftBands[0].w;
    else if (b == 4) return uFftBands[1].x;
    else if (b == 5) return uFftBands[1].y;
    else if (b == 6) return uFftBands[1].z;
    else if (b == 7) return uFftBands[1].w;
    else if (b == 8) return uFftBands[2].x;
    else if (b == 9) return uFftBands[2].y;
    else if (b == 10) return uFftBands[2].z;
    else if (b == 11) return uFftBands[2].w;
    else if (b == 12) return uFftBands[3].x;
    else if (b == 13) return uFftBands[3].y;
    else if (b == 14) return uFftBands[3].z;
    else if (b == 15) return uFftBands[3].w;
    else if (b == 16) return uFftBands[4].x;
    else if (b == 17) return uFftBands[4].y;
    else if (b == 18) return uFftBands[4].z;
    else if (b == 19) return uFftBands[4].w;
    else if (b == 20) return uFftBands[5].x;
    else if (b == 21) return uFftBands[5].y;
    else if (b == 22) return uFftBands[5].z;
    else if (b == 23) return uFftBands[5].w;
    else if (b == 24) return uFftBands[6].x;
    else if (b == 25) return uFftBands[6].y;
    else if (b == 26) return uFftBands[6].z;
    else if (b == 27) return uFftBands[6].w;
    else if (b == 28) return uFftBands[7].x;
    else if (b == 29) return uFftBands[7].y;
    else if (b == 30) return uFftBands[7].z;
    else return uFftBands[7].w;
}

vec3 rotateZ(vec3 v, float angle) {
    float c = cos(angle);
    float s = sin(angle);
    return vec3(v.x * c - v.y * s, v.x * s + v.y * c, v.z);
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
    vec3 world = aPos;
    vec3 norm = normalize(aNormal);
    vec4 instCol = vec4(1.0);
    float bandEnergy = uAudioStats.x;
    float spinPhase = 0.0;

    if (uDrawMode >= 1.5) {
        float span = max(1.0, uMapState.w);
        float wrappedZ = 12.0 - mod(aInstPosScale.z - uTimeParams.y, span);
        bandEnergy = sampleFftBand(int(clamp(aInstExtra.y + 0.5, 0.0, 31.0)));

        float dir = (aInstExtra.z >= 0.0) ? 1.0 : -1.0;
        float phase = abs(aInstExtra.z);
        float baseSpin = (uDrawMode < 2.5) ? 0.34 : 0.58;
        float stereoReact = (uDrawMode < 2.5)
            ? (bandEnergy * 0.24 + uAudioStats.y * 0.14)
            : (bandEnergy * 0.32 + uAudioStats.w * 0.16);
        float angleZ = aInstExtra.x + dir * (uTimeParams.z * baseSpin + phase * 1.35 + stereoReact);

        float radialBreath = 1.0 + 0.025 * bandEnergy + 0.015 * uTimeParams.w;
        vec3 scaledPos = vec3(aPos.xy * (aInstPosScale.w * radialBreath), aPos.z * aInstPosScale.w);
        vec3 localPos = rotateZ(scaledPos, angleZ);
        norm = normalize(rotateZ(aNormal, angleZ));
        world = vec3(aInstPosScale.x, aInstPosScale.y, wrappedZ) + localPos;

        instCol = aInstColor;
        spinPhase = phase;
    } else if (uDrawMode >= 0.5) {
        bandEnergy = sampleFftBand(int(clamp(aUv.x * 32.0, 0.0, 31.0)));
    }

    vLocalPos = world;
    vec3 bent = applyTrackCurve(world);

    vWorldPos = bent;
    vNormal = norm;
    vUv = aUv;
    vEmissiveMask = aEmissiveMask;
    vInstColor = instCol;
    vBandEnergy = bandEnergy;
    vRingSpinPhase = spinPhase;

    gl_Position = uViewProj * vec4(bent, 1.0);
}
