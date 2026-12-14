#version 300 es
precision highp float;

layout(std140) uniform SceneUniforms {
    mat4 uViewProj;
    vec4 uTrackParams;
    vec4 uTimeParams;      // x: uTrackPhase, y: uScrollZ, z: uTime, w: uBassPulse
    vec4 uPrimaryColor;
    vec4 uSecondaryColor;
    vec4 uCameraPos;
};

in vec3 vLocalPos;
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUv;
in float vEmissiveMask;

out vec4 fragColor;

float aaGridLine(float coord, float halfWidth) {
    float f = abs(fract(coord - 0.5) - 0.5);
    float fw = max(fwidth(coord), 0.0005);
    return 1.0 - smoothstep(halfWidth - fw, halfWidth + fw, f);
}

void main() {
    float x = vLocalPos.x;
    float zScrolled = vLocalPos.z - uTimeParams.y;

    // Dark obsidian asphalt base with subtle center lane sheen
    vec3 baseCol = vec3(0.025, 0.022, 0.058);

    // Subtle distance-safe grid lines using derivative AA (zero moire)
    float gridZ = aaGridLine(zScrolled * 0.25, 0.035);
    float gridX = aaGridLine((x + 4.8) / 1.6, 0.030);
    float subGrid = max(gridZ, gridX * 0.65);
    baseCol += uSecondaryColor.rgb * subGrid * 0.16;

    // Crisp lane dividers at x = -1.6 and x = +1.6
    float divDist = min(abs(x + 1.6), abs(x - 1.6));
    float divFw = max(fwidth(x), 0.002);
    float dashPattern = smoothstep(0.20, 0.28, abs(fract(zScrolled * 0.08) - 0.5));
    float laneDivider = (1.0 - smoothstep(0.045 - divFw, 0.045 + divFw, divDist)) * dashPattern;
    baseCol += uSecondaryColor.rgb * laneDivider * 0.90;

    // Center-lane scrolling chevrons (pointing forward -Z)
    float laneLocalX = abs(fract((x + 4.8) / 3.2) - 0.5) * 3.2;
    if (laneLocalX < 0.72) {
        float chevCoord = zScrolled * 0.09 + laneLocalX * 0.55;
        float chev = aaGridLine(chevCoord, 0.055);
        float chevFade = 1.0 - smoothstep(0.35, 0.72, laneLocalX);
        float pulse = 0.28 + 0.35 * uTimeParams.w;
        baseCol += uPrimaryColor.rgb * chev * chevFade * pulse;
    }

    // Outer road edge strips (|x| near 4.8) and raised neon side rails (vEmissiveMask > 0.5)
    float edgeGlow = exp(-abs(abs(x) - 4.78) * 14.0);
    baseCol += uPrimaryColor.rgb * edgeGlow * (0.75 + 0.35 * uTimeParams.w);

    if (vEmissiveMask > 0.5) {
        float railPulse = 0.85 + 0.30 * uTimeParams.w;
        vec3 railCol = mix(uPrimaryColor.rgb, uSecondaryColor.rgb, 0.25);
        baseCol = railCol * railPulse * vEmissiveMask;
    }

    // Distance horizon fog blending cleanly into synthwave horizon
    float dist = max(0.0, -vLocalPos.z);
    float fog = smoothstep(135.0, 218.0, dist);
    vec3 fogColor = mix(vec3(0.22, 0.03, 0.28), uPrimaryColor.rgb * 0.42, 0.55);
    vec3 finalCol = mix(baseCol, fogColor, fog);

    fragColor = vec4(finalCol, 1.0);
}
