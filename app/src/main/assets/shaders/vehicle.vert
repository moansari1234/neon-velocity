#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in float aEmissiveMask;

layout(std140) uniform SceneUniforms {
    mat4 uViewProj;
    vec4 uTrackParams;
    vec4 uTimeParams;
    vec4 uPrimaryColor;
    vec4 uSecondaryColor;
    vec4 uCameraPos;
    vec4 uEffectParams;
};

uniform mat4 uModel;

out vec3 vWorldPos;
out vec3 vNormal;
out float vEmissiveMask;

vec3 applyTrackCurve(vec3 worldPos) {
    float dz = max(0.0, -(worldPos.z - uTrackParams.x));
    float dzNorm = dz * 0.01;
    worldPos.x += uTrackParams.y * dzNorm * dzNorm * 8.0;
    worldPos.y += uTrackParams.z * dzNorm * dzNorm * 4.5
                + sin(dz * 0.035 + uTimeParams.x) * uTrackParams.w;
    return worldPos;
}

void main() {
    vec4 world = uModel * vec4(aPos, 1.0);
    vec3 bent = applyTrackCurve(world.xyz);
    vWorldPos = bent;
    vNormal = normalize(mat3(uModel) * aNormal);
    vEmissiveMask = aEmissiveMask;
    gl_Position = uViewProj * vec4(bent, 1.0);
}
