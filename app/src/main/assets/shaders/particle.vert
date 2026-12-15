#version 300 es
precision highp float;

layout(location = 0) in vec2 aQuadPos;
layout(location = 1) in vec4 aInstPosSize; // xyz: world pos, w: size
layout(location = 2) in vec4 aInstColor;   // rgb: HDR neon color, a: alpha

layout(std140) uniform SceneUniforms {
    mat4 uViewProj;
    vec4 uTrackParams;     // x: uCarZ, y: uTrackCurveX, z: uTrackCurveY, w: uTrackWaveAmp
    vec4 uTimeParams;
    vec4 uPrimaryColor;
    vec4 uSecondaryColor;
    vec4 uCameraPos;
    vec4 uEffectParams;
};

uniform vec3 uBillboardRight;
uniform vec3 uBillboardUp;

out vec2 vQuadUv;
out vec4 vColor;

vec3 applyTrackCurve(vec3 worldPos) {
    float dz = max(0.0, -(worldPos.z - uTrackParams.x));
    float dzNorm = dz * 0.01;
    worldPos.x += uTrackParams.y * dzNorm * dzNorm * 8.0;
    worldPos.y += uTrackParams.z * dzNorm * dzNorm * 4.5
                + sin(dz * 0.035 + uTimeParams.x) * uTrackParams.w;
    return worldPos;
}

void main() {
    vec3 center = applyTrackCurve(aInstPosSize.xyz);
    vec3 offset = (uBillboardRight * aQuadPos.x + uBillboardUp * aQuadPos.y) * aInstPosSize.w;
    vec3 worldPos = center + offset;

    vQuadUv = aQuadPos * 2.0;  // [-1, +1] radial space
    vColor = aInstColor;
    gl_Position = uViewProj * vec4(worldPos, 1.0);
}
