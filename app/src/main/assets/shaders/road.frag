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

layout(std140) uniform SpectrumUniforms {
    vec4 uFftBands[8];
    vec4 uAudioStats;      // x: subBass, y: bass, z: mid, w: high
    vec4 uMapState;        // x: mapId (0..4), y: bpm, z: beatPhase, w: corridorSpanZ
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
    int mapId = int(floor(uMapState.x + 0.5));
    float isOrbitalGlass = (mapId == 4) ? 1.0 : 0.0;

    // Overdrive prismatic road palette shift
    vec3 prism = hsvPaletteShift(fract(uTimeParams.z * 0.45 - vLocalPos.z * 0.012));
    vec3 primaryNeon = mix(uPrimaryColor.rgb, prism, overdrive * 0.72);
    vec3 secondaryNeon = mix(uSecondaryColor.rgb, hsvPaletteShift(fract(uTimeParams.z * 0.45 + 0.35)), overdrive * 0.65);

    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCameraPos.xyz - vWorldPos);
    float fresnel = pow(max(1.0 - max(dot(N, V), 0.0), 0.0001), 3.0);

    // Dark obsidian asphalt base (or translucent sapphire glass deck on Map 5)
    vec3 baseCol = mix(vec3(0.022, 0.020, 0.052),
                       vec3(0.016, 0.036, 0.095) + secondaryNeon * fresnel * 0.25,
                       isOrbitalGlass);
    vec3 glowAccum = vec3(0.0);

    // Distance-safe grid lines using derivative AA (zero moire)
    float gridZ = aaGridLine(zScrolled * 0.25, 0.035);
    float gridX = aaGridLine((x + 4.8) / 1.6, 0.030);
    float subGrid = max(gridZ, gridX * 0.65);
    vec3 gridCol = secondaryNeon * subGrid * (0.20 + 0.14 * isOrbitalGlass + 0.20 * overdrive);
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

    // Center-lane scrolling chevrons (computed unconditionally so fwidth stays uniform)
    float laneLocalX = abs(fract((x + 4.8) / 3.2) - 0.5) * 3.2;
    float chevCoord = zScrolled * 0.09 + laneLocalX * 0.55;
    float chevRaw = aaGridLine(chevCoord, 0.055);
    float chevMask = step(laneLocalX, 0.72);
    float chevFade = (1.0 - smoothstep(0.35, 0.72, laneLocalX)) * chevMask;
    float chevPulse = 0.42 + 0.55 * uTimeParams.w + 0.45 * overdrive;
    vec3 chevGlow = primaryNeon * (chevRaw * chevFade * chevPulse);
    baseCol += chevGlow;
    glowAccum += chevGlow * 1.15;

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

    // Distance horizon fog adapted to active map theme
    float dist = max(0.0, -vLocalPos.z);
    float fog = smoothstep(135.0, 218.0, dist);
    vec3 fogColor = mix(vec3(0.22, 0.03, 0.28), uPrimaryColor.rgb * 0.42, 0.55);
    if (mapId == 1) {
        fogColor = mix(vec3(0.03, 0.03, 0.09), uPrimaryColor.rgb * 0.25, 0.35);
    } else if (mapId == 3) {
        fogColor = mix(vec3(0.025, 0.015, 0.085), mix(uPrimaryColor.rgb, uSecondaryColor.rgb, 0.55) * 0.42, 0.60);
    } else if (mapId == 4) {
        fogColor = vec3(0.012, 0.010, 0.042);
    }

    vec3 finalCol = mix(baseCol, fogColor, fog);
    vec3 finalGlow = glowAccum * (1.0 - fog);

    // On Orbital Space Ring (mapId == 4), keep glass road translucent while keeping neon lanes/rails crisp.
    float featureAlpha = clamp(max(max(subGrid * 0.55, laneDivider), max(chevRaw * chevFade, edgeGlow)), 0.0, 1.0);
    float railAlpha = (vEmissiveMask > 0.5) ? 1.0 : 0.0;
    float glassAlpha = clamp(max(0.34 + 0.66 * featureAlpha, railAlpha), 0.34, 1.0);
    float roadAlpha = mix(1.0, glassAlpha, isOrbitalGlass);
    float emissiveAlpha = mix(1.0, clamp(max(finalGlow.r, max(finalGlow.g, finalGlow.b)), 0.0, 1.0), isOrbitalGlass);

    fragColor = vec4(finalCol, roadAlpha);
    emissiveColor = vec4(finalGlow, emissiveAlpha);
}
