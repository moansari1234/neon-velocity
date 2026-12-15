#version 300 es
precision highp float;

layout(std140) uniform SceneUniforms {
    mat4 uViewProj;
    vec4 uTrackParams;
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

uniform float uDrawMode;

in vec3 vLocalPos;
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUv;
in float vEmissiveMask;
in vec4 vInstColor;
in float vBandEnergy;
in float vWavePulse;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 emissiveColor;

vec3 safeNormalize(vec3 v) {
    float len = length(v);
    return (len > 0.0001) ? (v / len) : vec3(0.0, 1.0, 0.0);
}

float aaGridLine(float coord, float halfWidth) {
    float f = abs(fract(coord - 0.5) - 0.5);
    float fw = max(fwidth(coord), 0.0005);
    return 1.0 - smoothstep(halfWidth - fw, halfWidth + fw, f);
}

void main() {
    vec3 N = safeNormalize(vNormal);
    vec3 V = safeNormalize(uCameraPos.xyz - vWorldPos);
    float fresnel = pow(max(1.0 - max(dot(N, V), 0.0), 0.0001), 2.5);

    float overdrive = clamp(uEffectParams.x, 0.0, 1.0);
    float beatDrop = max(uTimeParams.w, uAudioStats.y);
    float highMid = clamp(0.55 * uAudioStats.z + 0.45 * uAudioStats.w, 0.0, 1.5);

    float waveArg = (-vLocalPos.z * 0.075) - (uMapState.z * 6.2831853 + uTimeParams.z * 4.5);
    float continuousWave = pow(max(0.5 + 0.5 * sin(waveArg), 0.0001), 4.0);
    float seqWave = mix(continuousWave, vWavePulse, step(1.5, uDrawMode));

    // Precompute fwidth()-based derivative AA lines in uniform control flow
    float zFlow = vUv.y - uTimeParams.y * 0.105;
    float longStreak = aaGridLine(vUv.x * 24.0, 0.045);
    float ringSeam = aaGridLine(zFlow * 0.5, 0.030);

    vec3 lit = vec3(0.0);
    vec3 glowOut = vec3(0.0);

    if (uDrawMode < 0.5) {
        // Outer octagonal tunnel shell & longitudinal speed-streak neon conduits
        if (vEmissiveMask < 0.5) {
            float streakDash = smoothstep(0.25, 0.85, fract(zFlow * 0.35 + vUv.x * 3.0));

            vec3 hullBase = vec3(0.016, 0.015, 0.042);
            vec3 waveTint = mix(uPrimaryColor.rgb, uSecondaryColor.rgb, seqWave);
            lit = hullBase * (0.65 + 0.45 * abs(N.y))
                + waveTint * (longStreak * streakDash * (0.22 + 0.35 * highMid) + ringSeam * 0.16)
                + waveTint * seqWave * beatDrop * 0.12
                + uSecondaryColor.rgb * fresnel * 0.10;
            glowOut = vec3(0.0);
        } else {
            float speedPulse = 0.65 + 0.35 * sin(vLocalPos.z * 0.38 + uTimeParams.y * 1.15 - uTimeParams.z * 9.0);
            float energy = (0.85 + 0.60 * beatDrop + 0.45 * vBandEnergy + 0.40 * overdrive) * speedPulse;
            vec3 conduitCol = mix(uSecondaryColor.rgb, uPrimaryColor.rgb, 0.35 + 0.50 * seqWave);
            lit = conduitCol * energy * vEmissiveMask;
            glowOut = lit * 0.95;
        }
    } else if (uDrawMode < 1.5) {
        // Internal hyperspace conduit rails & upper warp chevrons reacting to high/mid FFT
        float warpFlow = 0.62 + 0.38 * sin((-vLocalPos.z * 0.22) - uTimeParams.z * 11.0 + uTimeParams.y * 0.35);
        float fftDrive = 0.72 + 1.15 * vBandEnergy + 0.55 * highMid + 0.45 * overdrive;
        vec3 railCol = mix(uSecondaryColor.rgb, vec3(0.95, 0.98, 1.0), clamp(vBandEnergy * 0.45, 0.0, 0.50));
        railCol = mix(railCol, uPrimaryColor.rgb, 0.28 * seqWave);
        lit = railCol * vEmissiveMask * fftDrive * warpFlow;
        glowOut = lit;
    } else if (uDrawMode < 2.5) {
        // Instanced sculpted octagonal tunnel ribs (sequential traveling beat-drop wave)
        if (vEmissiveMask < 0.5) {
            vec3 L = safeNormalize(vec3(0.0, 0.35, 0.94));
            float ndl = max(dot(N, L), 0.0);
            vec3 waveBounce = mix(uPrimaryColor.rgb, uSecondaryColor.rgb, seqWave);
            lit = vec3(0.032, 0.030, 0.068) * (0.42 + 0.75 * ndl)
                + waveBounce * (fresnel * 0.42 + seqWave * beatDrop * 0.26);
            glowOut = vec3(0.0);
        } else {
            float dropEnergy = 0.70 + 1.45 * seqWave * (0.45 + 0.95 * beatDrop)
                             + 0.45 * vBandEnergy + 0.55 * overdrive;
            vec3 ribCol = mix(uPrimaryColor.rgb, uSecondaryColor.rgb, clamp(seqWave * 0.85 + 0.20 * overdrive, 0.0, 1.0));
            ribCol = mix(ribCol, vec3(1.0, 0.96, 1.0), clamp(seqWave * beatDrop * 0.45, 0.0, 0.50));
            lit = ribCol * vInstColor.rgb * vInstColor.a * vEmissiveMask * dropEnergy;
            glowOut = lit;
        }
    } else {
        // Instanced lower-wall speed-fin pylons
        if (vEmissiveMask < 0.5) {
            vec3 L = safeNormalize(vec3(0.0, 0.5, 0.86));
            float ndl = max(dot(N, L), 0.0);
            lit = vec3(0.028, 0.028, 0.062) * (0.45 + 0.70 * ndl)
                + uSecondaryColor.rgb * fresnel * (0.35 + 0.30 * seqWave);
            glowOut = vec3(0.0);
        } else {
            float finDrive = 0.82 + 0.75 * vBandEnergy + 0.65 * seqWave * beatDrop + 0.45 * overdrive;
            vec3 finCol = mix(uSecondaryColor.rgb, uPrimaryColor.rgb, 0.25 + 0.55 * seqWave);
            lit = finCol * vInstColor.rgb * vInstColor.a * vEmissiveMask * finDrive;
            glowOut = lit;
        }
    }

    float dist = max(0.0, -vLocalPos.z);
    float fog = smoothstep(150.0, 224.0, dist);
    vec3 fogColor = mix(vec3(0.025, 0.015, 0.085),
                        mix(uPrimaryColor.rgb, uSecondaryColor.rgb, 0.55) * 0.42,
                        0.60 + 0.25 * beatDrop);
    lit = mix(lit, fogColor, fog);
    glowOut *= (1.0 - fog * 0.88);

    fragColor = vec4(lit, 1.0);
    emissiveColor = vec4(glowOut, 1.0);
}
