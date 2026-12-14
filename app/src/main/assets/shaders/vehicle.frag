#version 300 es
precision highp float;

layout(std140) uniform SceneUniforms {
    mat4 uViewProj;
    vec4 uTrackParams;
    vec4 uTimeParams;
    vec4 uPrimaryColor;
    vec4 uSecondaryColor;
    vec4 uCameraPos;
};

uniform vec4 uBodyColor;
uniform vec4 uTrimColor;

in vec3 vWorldPos;
in vec3 vNormal;
in float vEmissiveMask;

out vec4 fragColor;

void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCameraPos.xyz - vWorldPos);

    // Key sun light ahead on the horizon + neon underglow bounce
    vec3 Lsun = normalize(vec3(0.15, 0.38, -0.91));
    float ndl = max(dot(N, Lsun), 0.0);

    vec3 Lfill = normalize(vec3(0.0, 1.0, 0.2));
    float topFill = max(dot(N, Lfill), 0.0);

    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.0);

    vec3 halfVec = normalize(Lsun + V);
    float spec = pow(max(dot(N, halfVec), 0.0), 42.0);

    vec3 baseBody = uBodyColor.rgb;
    vec3 lit = baseBody * (0.28 + 0.55 * topFill)
             + uPrimaryColor.rgb * ndl * 0.35
             + uSecondaryColor.rgb * fresnel * 0.72
             + vec3(0.95, 0.85, 1.0) * spec * 0.65;

    // Ground bounce tint for downward-facing chassis panels
    float groundBounce = max(-N.y, 0.0);
    lit += uSecondaryColor.rgb * groundBounce * 0.32;

    // Neon emissive slots (tail bar, side trim, headlight slits, wheel rims)
    if (vEmissiveMask > 0.5) {
        float pulse = 1.0 + 0.18 * uTimeParams.w;
        vec3 emissive = mix(uTrimColor.rgb, vec3(1.0), 0.15) * vEmissiveMask * pulse;
        lit = mix(lit, emissive, clamp(vEmissiveMask, 0.0, 1.0));
    }

    fragColor = vec4(lit, 1.0);
}
