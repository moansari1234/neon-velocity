#version 300 es
precision highp float;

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
    vec4 uMapState;        // x: mapId (0..4), y: bpm, z: beatPhase, w: corridorSpanZ
};

in vec2 vNdc;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 emissiveColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

void main() {
    float aspect = max(0.5, uCameraPos.w);
    vec2 uv = vec2(vNdc.x * aspect, vNdc.y);
    int mapId = int(floor(uMapState.x + 0.5));

    // Horizon line shifts subtly with track curve Y
    float horizonY = -0.05 + uTrackParams.z * 0.08;
    float skyH = clamp((vNdc.y - horizonY) * 0.95, 0.0, 1.0);

    vec3 skyTop = vec3(0.018, 0.014, 0.058);
    vec3 skyMid = vec3(0.090, 0.026, 0.195);
    vec3 skyHorizon = mix(vec3(0.24, 0.03, 0.30), uPrimaryColor.rgb * 0.44, 0.55);

    if (mapId == 1) {
        // Cyberpunk Metropolis: deep electric indigo cyber-night sky
        skyTop = vec3(0.010, 0.014, 0.042);
        skyMid = vec3(0.028, 0.034, 0.105);
        skyHorizon = mix(vec3(0.06, 0.05, 0.16), mix(uPrimaryColor.rgb, uSecondaryColor.rgb, 0.55) * 0.28, 0.55);
    } else if (mapId == 2) {
        // Vaporwave Ocean Grid: pastel-neon twilight horizon
        skyTop = vec3(0.025, 0.016, 0.088);
        skyMid = mix(vec3(0.14, 0.04, 0.26), uSecondaryColor.rgb * 0.22, 0.42);
        skyHorizon = mix(uPrimaryColor.rgb * 0.42, uSecondaryColor.rgb * 0.38, 0.48);
    } else if (mapId == 3) {
        // Neon Hyperspace Tunnel: deep hyperspace void
        skyTop = vec3(0.006, 0.006, 0.022);
        skyMid = vec3(0.016, 0.012, 0.052);
        skyHorizon = mix(vec3(0.04, 0.02, 0.10), uPrimaryColor.rgb * 0.18, 0.45);
    } else if (mapId == 4) {
        // Orbital Space Ring: deep cosmos & subtle nebula bands
        float nebWave = 0.5 + 0.5 * sin(uv.x * 2.4 + uv.y * 3.1 + uTimeParams.z * 0.08);
        skyTop = vec3(0.005, 0.006, 0.020);
        skyMid = mix(vec3(0.014, 0.016, 0.055), uSecondaryColor.rgb * 0.10, nebWave * 0.45);
        skyHorizon = mix(vec3(0.018, 0.012, 0.052), uPrimaryColor.rgb * 0.12, 0.35 + 0.25 * nebWave);
    }

    vec3 col = mix(skyHorizon, skyMid, smoothstep(0.0, 0.38, skyH));
    col = mix(col, skyTop, smoothstep(0.32, 0.95, skyH));

    // Below horizon void / reflection
    if (vNdc.y < horizonY) {
        float below = clamp((horizonY - vNdc.y) * 3.0, 0.0, 1.0);
        vec3 abyssCol = (mapId == 4) ? vec3(0.005, 0.007, 0.024) : vec3(0.014, 0.010, 0.038);
        col = mix(skyHorizon * 0.65, abyssCol, below);
    }

    // Subtle twinkling stars (full-screen in Orbital Space Ring, upper sky in others)
    float starMask = (mapId == 4) ? 1.0 : smoothstep(horizonY + 0.04, horizonY + 0.35, vNdc.y);
    if (starMask > 0.001) {
        float density = (mapId == 4) ? 68.0 : 55.0;
        float threshold = (mapId == 4) ? 0.955 : 0.975;
        vec2 starCoord = (uv + vec2(uTrackParams.y * 0.04, uTrackParams.z * 0.02)) * density;
        vec2 starGrid = floor(starCoord);
        vec2 starLocal = fract(starCoord) - 0.5;
        float rnd = hash21(starGrid);
        if (rnd > threshold) {
            float d = length(starLocal);
            float twinkle = 0.65 + 0.35 * sin(uTimeParams.z * 2.4 + rnd * 62.0);
            float star = smoothstep(0.22, 0.02, d) * twinkle * starMask;
            vec3 starTint = mix(vec3(0.85, 0.92, 1.0), uSecondaryColor.rgb, fract(rnd * 19.3) * 0.35);
            col += starTint * star;
        }
    }

    vec3 glowOut = vec3(0.0);

    // Segmented Retro Outrun Horizon Sun (Outrun Sunset & Vaporwave Ocean)
    if (mapId == 0 || mapId == 2) {
        vec2 sunCenter = vec2(uTrackParams.y * 0.32, horizonY + 0.28);
        float subPulse = max(uTimeParams.w, uAudioStats.x);
        float sunRadius = 0.30 + subPulse * 0.024;
        float dist = length(uv - sunCenter);

        if (dist < sunRadius * 1.45 && vNdc.y > horizonY - 0.02) {
            float sunMask = 1.0 - smoothstep(sunRadius - 0.008, sunRadius + 0.008, dist);
            float tSun = clamp((uv.y - (sunCenter.y - sunRadius)) / (2.0 * sunRadius), 0.0, 1.0);
            vec3 sunBot = uPrimaryColor.rgb * 1.15;
            vec3 sunTop = (mapId == 2) ? mix(vec3(1.0, 0.85, 0.35), uSecondaryColor.rgb, 0.30)
                                       : vec3(1.0, 0.85, 0.16);
            vec3 sunCol = mix(sunBot, sunTop, pow(max(tSun, 0.0001), 0.85));

            // Horizontal scanline bands across lower half of sun
            float bandMask = 1.0;
            if (tSun < 0.56) {
                float stripes = fract(tSun * 15.0);
                float cutWidth = mix(0.42, 0.08, tSun / 0.56);
                bandMask = smoothstep(cutWidth - 0.04, cutWidth + 0.04, stripes);
            }

            float halo = exp(-max(0.0, dist - sunRadius * 0.85) * 7.5) * 0.55;
            col += mix(uPrimaryColor.rgb, vec3(1.0, 0.45, 0.25), 0.35) * halo;
            col = mix(col, sunCol * 1.25, sunMask * bandMask);
            glowOut += sunCol * sunMask * bandMask * (0.95 + 0.30 * subPulse);
        }
    }

    // Horizon laser bloom line (subtle in Orbital / Hyperspace, vivid in open highway maps)
    float horizonStrength = (mapId == 3 || mapId == 4) ? 0.18 : 0.52;
    float hLine = exp(-abs(vNdc.y - horizonY) * 28.0);
    vec3 horizonGlow = mix(uPrimaryColor.rgb, uSecondaryColor.rgb, 0.35 + 0.25 * uEffectParams.x);
    col += horizonGlow * hLine * horizonStrength;
    glowOut += horizonGlow * hLine * horizonStrength;

    fragColor = vec4(col, 1.0);
    emissiveColor = vec4(glowOut, 1.0);
}
