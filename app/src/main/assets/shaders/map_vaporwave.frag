#version 300 es
precision highp float;

layout(std140) uniform SceneUniforms {
    mat4 uViewProj;
    vec4 uTrackParams;
    vec4 uTimeParams;      // x: uTrackPhase, y: uScrollZ, z: uTime, w: uBassPulse
    vec4 uPrimaryColor;
    vec4 uSecondaryColor;
    vec4 uCameraPos;
    vec4 uEffectParams;    // x: overdrive, y: hitFlash, z: invulnAlpha, w: smoothEnergy
};

layout(std140) uniform SpectrumUniforms {
    vec4 uFftBands[8];
    vec4 uAudioStats;      // x: subBass, y: bass, z: mid, w: high
    vec4 uMapState;        // x: mapId, y: bpm, z: beatPhase, w: corridorSpanZ
};

in vec3 vLocalPos;
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vGridUv;
in float vEmissiveMask;
in float vDrawMode;
in float vFftLevel;
in float vWaveCrest;
in float vMonoId;
in vec4 vInstColor;
in float vLocalZ;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 emissiveColor;

float aaGridLine(float coord, float halfWidth) {
    float f = abs(fract(coord - 0.5) - 0.5);
    float fw = max(fwidth(coord), 0.0005);
    float line = 1.0 - smoothstep(halfWidth - fw, halfWidth + fw, f);
    return line * clamp(1.0 - fw * 0.85, 0.0, 1.0);
}

vec3 safeNormalize(vec3 v) {
    float l = length(v);
    return (l > 1e-5) ? (v / l) : vec3(0.0, 1.0, 0.0);
}

void main() {
    vec3 N = safeNormalize(vNormal);
    vec3 V = safeNormalize(uCameraPos.xyz - vWorldPos);
    float fresnel = pow(max(1.0 - max(dot(N, V), 0.0), 0.0001), 2.8);
    float overdrive = clamp(uEffectParams.x, 0.0, 1.0);

    vec3 primary = uPrimaryColor.rgb * vInstColor.rgb;
    vec3 secondary = uSecondaryColor.rgb * vInstColor.rgb;
    float emissiveScale = max(0.5, vInstColor.a);

    vec3 lit = vec3(0.0);
    vec3 glowOut = vec3(0.0);
    float dist = max(0.0, -vLocalZ);
    vec3 fogColor = mix(vec3(0.22, 0.03, 0.28), uPrimaryColor.rgb * 0.42, 0.55);

    if (vDrawMode < 0.5) {
        // Backdrop: Reflective cyan/pink derivative-AA grid ocean
        float gx = aaGridLine(vGridUv.x, 0.038);
        float gz = aaGridLine(vGridUv.y, 0.038);

        // Specular reflection off sunset horizon sun ahead along -Z
        vec3 Lsun = safeNormalize(vec3(0.0, 0.28, -0.96));
        vec3 halfVec = safeNormalize(Lsun + V);
        float sunSpec = pow(max(dot(N, halfVec), 0.0001), 36.0);

        vec3 waterBase = vec3(0.015, 0.012, 0.056)
                       + mix(secondary, primary, 0.45) * fresnel * 0.55
                       + mix(primary, vec3(1.0, 0.82, 0.25), 0.55) * sunSpec * 0.75;

        float crestBoost = 0.75 + 0.70 * vWaveCrest + 0.50 * uAudioStats.z + 0.35 * overdrive;
        vec3 gridNeon = secondary * gx * crestBoost + primary * gz * (crestBoost * 0.92);

        lit = waterBase + gridNeon;
        glowOut = gridNeon * 1.12 + mix(primary, vec3(1.0, 0.82, 0.25), 0.5) * sunSpec * 0.45;

        float fog = smoothstep(140.0, 218.0, dist);
        lit = mix(lit, fogColor, fog);
        glowOut *= (1.0 - fog);
    } else if (vDrawMode < 1.5) {
        // Secondary: Giant orbiting wireframe geometric monoliths
        float lineU = aaGridLine(vGridUv.x, 0.055);
        float lineV = aaGridLine(vGridUv.y, 0.055);
        float rawDiag = aaGridLine(vGridUv.x - vGridUv.y, 0.038);
        float lineDiag = (vMonoId < 0.5) ? rawDiag : 0.0;
        float wire = max(lineU, max(lineV, lineDiag));

        vec3 monoTint = mix(secondary, primary, clamp(vMonoId * 0.45, 0.0, 1.0));
        float pulse = 1.05 + 0.55 * uAudioStats.z + 0.35 * uTimeParams.w + 0.40 * overdrive;
        vec3 bodyCol = vec3(0.025, 0.018, 0.072) + monoTint * fresnel * 0.42;

        lit = bodyCol + monoTint * wire * pulse;
        glowOut = monoTint * wire * pulse * 1.12;
    } else {
        // Corridor Prop: Floating wireframe monolith buoys
        float lineU = aaGridLine(vGridUv.x, 0.065);
        float lineV = aaGridLine(vGridUv.y, 0.065);
        float wire = max(lineU, lineV);

        vec3 buoyCol = mix(primary, secondary, step(1.35, vEmissiveMask));
        float pulse = (1.05 + 0.65 * vFftLevel + 0.35 * uTimeParams.w + 0.35 * overdrive) * emissiveScale;
        vec3 bodyCol = vec3(0.024, 0.018, 0.068) + buoyCol * fresnel * 0.40;

        lit = bodyCol + buoyCol * wire * pulse;
        glowOut = buoyCol * wire * pulse * 1.12;

        float fog = smoothstep(145.0, 218.0, dist);
        lit = mix(lit, fogColor, fog);
        glowOut *= (1.0 - fog);
    }

    fragColor = vec4(lit, 1.0);
    emissiveColor = vec4(glowOut, 1.0);
}
