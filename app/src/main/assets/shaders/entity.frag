#version 300 es
precision highp float;

layout(std140) uniform SceneUniforms {
    mat4 uViewProj;
    vec4 uTrackParams;
    vec4 uTimeParams;      // x: uTrackPhase, y: uScrollZ, z: uTime, w: uBassPulse
    vec4 uPrimaryColor;
    vec4 uSecondaryColor;
    vec4 uCameraPos;
    vec4 uEffectParams;
};

in vec3 vWorldPos;
in vec3 vNormal;
in float vLocalZ;
in float vEmissiveMask;
in vec4 vInstColor;
in float vIsObstacle;
in float vPulse;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 emissiveColor;

void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCameraPos.xyz - vWorldPos);
    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 2.5);

    float dist = max(0.0, -vLocalZ);
    float fog = smoothstep(140.0, 218.0, dist);
    vec3 fogColor = mix(vec3(0.22, 0.03, 0.28), uPrimaryColor.rgb * 0.42, 0.55);

    vec3 lit = vec3(0.0);
    vec3 glowOut = vec3(0.0);

    if (vIsObstacle < 0.5) {
        // Collectible Beat Orb: bright white diamond core + outer pulsing neon aura
        float intensity = max(1.0, vInstColor.a) * (1.05 + 0.35 * vPulse + 0.25 * uTimeParams.w);
        if (vEmissiveMask > 1.7) {
            vec3 coreCol = mix(vec3(1.85, 1.95, 2.10), vInstColor.rgb * 1.65, 0.25) * intensity;
            lit = coreCol;
            glowOut = coreCol;
        } else {
            vec3 auraCol = vInstColor.rgb * (1.25 + 0.65 * fresnel) * intensity;
            lit = auraCol;
            glowOut = auraCol * 1.15;
        }
    } else {
        // Obstacle Barrier: dark armored frame + blazing red/amber chevron hazard beams
        if (vEmissiveMask < 0.5) {
            vec3 L = normalize(vec3(0.15, 0.60, 0.75));
            float ndl = max(dot(N, L), 0.0);
            lit = vec3(0.055, 0.045, 0.075) * (0.45 + 0.75 * ndl)
                + vec3(1.0, 0.25, 0.05) * fresnel * 0.45;
            glowOut = vec3(0.0);
        } else {
            float strobe = 0.85 + 0.15 * sin(uTimeParams.z * 16.0);
            float pulse = (1.50 + 0.55 * uTimeParams.w) * strobe;
            vec3 warnCol = mix(vec3(1.0, 0.14, 0.04), vec3(1.0, 0.58, 0.04),
                               clamp((vEmissiveMask - 1.5) * 2.2, 0.0, 1.0));
            lit = warnCol * pulse;
            glowOut = warnCol * pulse;
        }
    }

    lit = mix(lit, fogColor, fog);
    glowOut *= (1.0 - fog);

    fragColor = vec4(lit, 1.0);
    emissiveColor = vec4(glowOut, 1.0);
}
