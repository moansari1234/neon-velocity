#version 300 es
precision highp float;

layout(std140) uniform SceneUniforms {
    mat4 uViewProj;
    vec4 uTrackParams;
    vec4 uTimeParams;      // x: uTrackPhase, y: uScrollZ, z: uTime, w: uBassPulse
    vec4 uPrimaryColor;
    vec4 uSecondaryColor;
    vec4 uCameraPos;
    vec4 uEffectParams;    // x: uOverdriveFactor, y: uHitFlashFactor, z: uInvulnAlpha, w: uSmoothEnergy
};

in vec3 vLocalPos;
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUv;
in float vEmissiveMask;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 emissiveColor;

float aaGridLine(float coord, float halfWidth) {
    float f = abs(fract(coord - 0.5) - 0.5);
    float fw = max(fwidth(coord), 0.0005);
    return 1.0 - smoothstep(halfWidth - fw, halfWidth + fw, f);
}

vec3 hsvPaletteShift(float h) {
    vec3 k = vec3(1.0, 2.0 / 3.0, 1.0 / 3.0);
    vec3 p = abs(fract(vec3(h) + k) * 6.0 - 3.0);
    return clamp(p - 1.0, 0.0, 1.0);
}

void main() {
    float x = vLocalPos.x;
    float zScrolled = vLocalPos.z - uTimeParams.y;
    float overdrive = clamp(uEffectParams.x, 0.0, 1.0);

    // Overdrive prismatic road palette shift
    vec3 prism = hsvPaletteShift(fract(uTimeParams.z * 0.45 - vLocalPos.z * 0.012));
    vec3 primaryNeon = mix(uPrimaryColor.rgb, prism, overdrive * 0.72);
    vec3 secondaryNeon = mix(uSecondaryColor.rgb, hsvPaletteShift(fract(uTimeParams.z * 0.45 + 0.35)), overdrive * 0.65);

    // Dark obsidian asphalt base (zero emissive bleed)
    vec3 baseCol = vec3(0.022, 0.020, 0.052);
    vec3 glowAccum = vec3(0.0);

    // Subtle distance-safe grid lines using derivative AA (zero moire)
    float gridZ = aaGridLine(zScrolled * 0.25, 0.035);
    float gridX = aaGridLine((x + 4.8) / 1.6, 0.030);
    float subGrid = max(gridZ, gridX * 0.65);
    vec3 gridCol = secondaryNeon * subGrid * (0.20 + 0.20 * overdrive);
    baseCol += gridCol;
    glowAccum += gridCol * 0.85;

    // Crisp lane dividers at x = -1.6 and x = +1.6
    float divDist = min(abs(x + 1.6), abs(x - 1.6));
    float divFw = max(fwidth(x), 0.002);
    float dashPattern = smoothstep(0.20, 0.28, abs(fract(zScrolled * 0.08) - 0.5));
    float laneDivider = (1.0 - smoothstep(0.045 - divFw, 0.045 + divFw, divDist)) * dashPattern;
    vec3 divGlow = secondaryNeon * laneDivider * (1.25 + 0.45 * overdrive);
    baseCol += divGlow;
    glowAccum += divGlow;

    // Center-lane scrolling chevrons (pointing forward -Z)
    float laneLocalX = abs(fract((x + 4.8) / 3.2) - 0.5) * 3.2;
    if (laneLocalX < 0.72) {
        float chevCoord = zScrolled * 0.09 + laneLocalX * 0.55;
        float chev = aaGridLine(chevCoord, 0.055);
        float chevFade = 1.0 - smoothstep(0.35, 0.72, laneLocalX);
        float pulse = 0.42 + 0.55 * uTimeParams.w + 0.45 * overdrive;
        vec3 chevGlow = primaryNeon * chev * chevFade * pulse;
        baseCol += chevGlow;
        glowAccum += chevGlow * 1.15;
    }

    // Outer road edge strips (|x| near 4.8) and raised neon side rails (vEmissiveMask > 0.5)
    float edgeGlow = exp(-abs(abs(x) - 4.78) * 14.0);
    vec3 edgeNeon = primaryNeon * edgeGlow * (1.05 + 0.50 * uTimeParams.w + 0.45 * overdrive);
    baseCol += edgeNeon;
    glowAccum += edgeNeon * 1.20;

    if (vEmissiveMask > 0.5) {
        float railPulse = 1.15 + 0.45 * uTimeParams.w + 0.55 * overdrive;
        vec3 railCol = mix(primaryNeon, secondaryNeon, 0.28) * railPulse * vEmissiveMask;
        baseCol = railCol;
        glowAccum = railCol;
    }

    // Distance horizon fog blending cleanly into synthwave horizon
    float dist = max(0.0, -vLocalPos.z);
    float fog = smoothstep(135.0, 218.0, dist);
    vec3 fogColor = mix(vec3(0.22, 0.03, 0.28), uPrimaryColor.rgb * 0.42, 0.55);
    vec3 finalCol = mix(baseCol, fogColor, fog);
    vec3 finalGlow = glowAccum * (1.0 - fog);

    fragColor = vec4(finalCol, 1.0);
    emissiveColor = vec4(finalGlow, 1.0);
}
