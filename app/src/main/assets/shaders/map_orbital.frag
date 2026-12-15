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
in float vRingSpinPhase;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 emissiveColor;

vec3 safeNormalize(vec3 v) {
    float len = length(v);
    return (len > 0.0001) ? (v / len) : vec3(0.0, 1.0, 0.0);
}

void main() {
    vec3 N = safeNormalize(vNormal);
    vec3 V = safeNormalize(uCameraPos.xyz - vWorldPos);
    float fresnel = pow(max(1.0 - max(dot(N, V), 0.0), 0.0001), 2.6);
    float stripeFw = max(fwidth(vUv.y * 16.0), 0.02);

    float overdrive = clamp(uEffectParams.x, 0.0, 1.0);
    float bassPulse = max(uTimeParams.w, uAudioStats.y);

    vec3 lit = vec3(0.0);
    vec3 glowOut = vec3(0.0);

    if (uDrawMode < 0.5) {
        if (vEmissiveMask >= 1.95) {
            // 3D diamond starfield (above and below the transparent glass road)
            float twinkle = 0.62 + 0.38 * sin(uTimeParams.z * 3.1 + vUv.x * 62.831853);
            vec3 starTint = mix(vec3(0.88, 0.94, 1.0), uSecondaryColor.rgb, step(0.45, vUv.y) * 0.65);
            starTint = mix(starTint, uPrimaryColor.rgb, step(0.78, vUv.y) * 0.70);
            float intensity = (1.15 + 0.25 * uTimeParams.w + 0.25 * overdrive) * twinkle;
            lit = starTint * intensity * (vEmissiveMask * 0.55);
            glowOut = lit * 0.78;
        } else if (vEmissiveMask >= 0.75) {
            // Tilted multi-band glowing planetary ring
            vec3 ringTint = mix(uPrimaryColor.rgb, uSecondaryColor.rgb, clamp(vUv.x, 0.0, 1.0));
            ringTint = mix(ringTint, vec3(1.0, 0.85, 0.45), smoothstep(0.38, 0.62, vUv.x) * (1.0 - smoothstep(0.62, 0.82, vUv.x)) * 0.45);
            float shimmer = 0.88 + 0.12 * sin(vUv.y * 37.6991 + uTimeParams.z * 1.8);
            float power = (0.85 + 0.35 * bassPulse + 0.30 * overdrive) * shimmer;
            lit = ringTint * vEmissiveMask * power;
            glowOut = lit * 0.85;
        } else {
            // Giant Synth Planet sphere with horizontal retro scanline bands & atmospheric limb
            vec3 L = safeNormalize(vec3(-0.45, 0.55, 0.70));
            float ndl = smoothstep(-0.15, 0.85, dot(N, L));

            vec3 synthGrad = mix(uPrimaryColor.rgb * 1.15, vec3(0.18, 0.05, 0.42), smoothstep(0.15, 0.92, vUv.y));
            float bandCut = 1.0;
            if (vUv.y < 0.58) {
                float stripes = fract(vUv.y * 16.0);
                float cutW = mix(0.42, 0.08, clamp(vUv.y / 0.58, 0.0, 1.0));
                bandCut = smoothstep(cutW - stripeFw, cutW + stripeFw, stripes);
            }

            vec3 nightCol = vec3(0.024, 0.014, 0.068);
            vec3 surface = mix(nightCol, synthGrad * (0.45 + 0.85 * ndl), bandCut);
            vec3 limbCol = mix(uSecondaryColor.rgb, uPrimaryColor.rgb, 0.40) * fresnel * (1.15 + 0.45 * uAudioStats.x);
            lit = surface + limbCol;
            glowOut = limbCol * 0.90 + synthGrad * bandCut * ndl * (0.28 + 0.25 * uAudioStats.x);
        }
    } else if (uDrawMode < 1.5) {
        if (vEmissiveMask < 0.15) {
            // Dark orbital megastructure arch truss
            vec3 L = safeNormalize(vec3(0.25, 0.65, 0.72));
            float ndl = max(dot(N, L), 0.0);
            lit = vec3(0.025, 0.028, 0.058) * (0.45 + 0.65 * ndl)
                + uSecondaryColor.rgb * fresnel * 0.35;
            glowOut = vec3(0.0);
        } else if (vEmissiveMask < 0.75) {
            // Secondary moon
            vec3 L = safeNormalize(vec3(0.55, 0.50, 0.66));
            float ndl = smoothstep(-0.10, 0.85, dot(N, L));
            vec3 moonBase = mix(vec3(0.04, 0.03, 0.10), uSecondaryColor.rgb * 0.85, ndl);
            vec3 rim = uPrimaryColor.rgb * fresnel * 0.95;
            lit = moonBase + rim;
            glowOut = rim * 0.80;
        } else {
            // Deep orbital beacon arc & FFT-reactive beacon pylons
            float beaconPulse = 0.80 + 1.15 * vBandEnergy + 0.35 * uAudioStats.z + 0.35 * overdrive;
            vec3 beaconCol = mix(uSecondaryColor.rgb, uPrimaryColor.rgb, clamp(vBandEnergy * 0.85, 0.0, 1.0));
            lit = beaconCol * vEmissiveMask * beaconPulse;
            glowOut = lit;
        }
    } else {
        // Instanced 360-degree outer orbital rings (uDrawMode ~ 2) & counter-rotating inner gyro rings (uDrawMode ~ 3)
        float isInnerGyro = step(2.5, uDrawMode);
        if (vEmissiveMask < 0.5) {
            vec3 L = safeNormalize(vec3(0.20, 0.65, 0.73));
            float ndl = max(dot(N, L), 0.0);
            vec3 rimTint = mix(uPrimaryColor.rgb, uSecondaryColor.rgb, isInnerGyro);
            lit = vec3(0.028, 0.030, 0.068) * (0.42 + 0.78 * ndl)
                + rimTint * fresnel * (0.45 + 0.40 * vBandEnergy);
            glowOut = vec3(0.0);
        } else {
            float freqReact = 0.78 + 1.25 * vBandEnergy + 0.45 * bassPulse + 0.50 * overdrive;
            vec3 outerCol = mix(uPrimaryColor.rgb, uSecondaryColor.rgb, clamp(0.28 + 0.60 * vBandEnergy, 0.0, 1.0));
            vec3 innerCol = mix(uSecondaryColor.rgb, uPrimaryColor.rgb, clamp(0.22 + 0.55 * vBandEnergy, 0.0, 1.0));
            vec3 ringCol = mix(outerCol, innerCol, isInnerGyro);
            ringCol = mix(ringCol, vec3(0.95, 0.98, 1.0), clamp(vBandEnergy * 0.35, 0.0, 0.35));
            lit = ringCol * vInstColor.rgb * vInstColor.a * vEmissiveMask * freqReact;
            glowOut = lit;
        }

        float dist = max(0.0, -vLocalPos.z);
        float fog = smoothstep(155.0, 226.0, dist);
        vec3 spaceFog = vec3(0.012, 0.010, 0.042);
        lit = mix(lit, spaceFog, fog);
        glowOut *= (1.0 - fog);
    }

    fragColor = vec4(lit, 1.0);
    emissiveColor = vec4(glowOut, 1.0);
}
