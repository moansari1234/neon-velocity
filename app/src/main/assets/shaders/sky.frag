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

    // Horizon line shifts subtly with track curve Y
    float horizonY = -0.05 + uTrackParams.z * 0.08;
    float skyH = clamp((vNdc.y - horizonY) * 0.95, 0.0, 1.0);

    // Deep synthwave sky gradient
    vec3 skyTop = vec3(0.018, 0.014, 0.058);
    vec3 skyMid = vec3(0.090, 0.026, 0.195);
    vec3 skyHorizon = mix(vec3(0.24, 0.03, 0.30), uPrimaryColor.rgb * 0.44, 0.55);

    vec3 col = mix(skyHorizon, skyMid, smoothstep(0.0, 0.38, skyH));
    col = mix(col, skyTop, smoothstep(0.32, 0.95, skyH));

    // Below horizon dark void reflection
    if (vNdc.y < horizonY) {
        float below = clamp((horizonY - vNdc.y) * 3.0, 0.0, 1.0);
        col = mix(skyHorizon * 0.65, vec3(0.014, 0.010, 0.038), below);
    }

    // Subtle twinkling stars in upper sky (non-emissive so sky never blooms)
    if (vNdc.y > horizonY + 0.04) {
        vec2 starGrid = floor((uv + vec2(uTrackParams.y * 0.04, 0.0)) * 55.0);
        vec2 starLocal = fract((uv + vec2(uTrackParams.y * 0.04, 0.0)) * 55.0) - 0.5;
        float rnd = hash21(starGrid);
        if (rnd > 0.975) {
            float d = length(starLocal);
            float twinkle = 0.65 + 0.35 * sin(uTimeParams.z * 2.4 + rnd * 62.0);
            float star = smoothstep(0.22, 0.02, d) * twinkle *
                         smoothstep(horizonY + 0.04, horizonY + 0.35, vNdc.y);
            col += vec3(0.85, 0.92, 1.0) * star;
        }
    }

    // Segmented Retro Outrun Horizon Sun shifted smoothly with track curve
    vec2 sunCenter = vec2(uTrackParams.y * 0.32, horizonY + 0.28);
    float sunRadius = 0.31 + uTimeParams.w * 0.015;
    float dist = length(uv - sunCenter);

    vec3 glowOut = vec3(0.0);

    if (dist < sunRadius * 1.45 && vNdc.y > horizonY - 0.02) {
        float sunMask = 1.0 - smoothstep(sunRadius - 0.008, sunRadius + 0.008, dist);
        float tSun = clamp((uv.y - (sunCenter.y - sunRadius)) / (2.0 * sunRadius), 0.0, 1.0);
        vec3 sunBot = uPrimaryColor.rgb * 1.15;
        vec3 sunTop = vec3(1.0, 0.85, 0.16);
        vec3 sunCol = mix(sunBot, sunTop, pow(tSun, 0.85));

        // Horizontal scanline bands across lower half of sun
        float bandMask = 1.0;
        if (tSun < 0.56) {
            float stripes = fract(tSun * 15.0);
            float cutWidth = mix(0.42, 0.08, tSun / 0.56);
            bandMask = smoothstep(cutWidth - 0.04, cutWidth + 0.04, stripes);
        }

        // Outer sun atmospheric halo
        float halo = exp(-max(0.0, dist - sunRadius * 0.85) * 7.5) * 0.55;
        col += mix(uPrimaryColor.rgb, vec3(1.0, 0.45, 0.25), 0.35) * halo;
        col = mix(col, sunCol * 1.25, sunMask * bandMask);
        glowOut += sunCol * sunMask * bandMask * (0.95 + 0.25 * uTimeParams.w);
    }

    // Horizon laser bloom line
    float hLine = exp(-abs(vNdc.y - horizonY) * 28.0);
    vec3 horizonGlow = mix(uPrimaryColor.rgb, uSecondaryColor.rgb, 0.35 + 0.25 * uEffectParams.x);
    col += horizonGlow * hLine * 0.50;
    glowOut += horizonGlow * hLine * 0.55;

    fragColor = vec4(col, 1.0);
    emissiveColor = vec4(glowOut, 1.0);
}
