#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in float aEmissiveMask;

// Per-instance attributes (divisor = 1)
layout(location = 4) in vec4 aInstPosScale; // xyz: base world pos, w: uniform scale
layout(location = 5) in vec4 aInstColor;    // rgb: neon tint, a: emissive intensity
layout(location = 6) in vec4 aInstExtra;    // x: yawRad, y: isObstacle (0 or 1), z: pulse, w: unused

layout(std140) uniform SceneUniforms {
    mat4 uViewProj;
    vec4 uTrackParams;     // x: uCarZ, y: uTrackCurveX, z: uTrackCurveY, w: uTrackWaveAmp
    vec4 uTimeParams;      // x: uTrackPhase, y: uScrollZ, z: uTime, w: uBassPulse
    vec4 uPrimaryColor;
    vec4 uSecondaryColor;
    vec4 uCameraPos;       // xyz: pos, w: aspectRatio
    vec4 uEffectParams;
};

out vec3 vWorldPos;
out vec3 vNormal;
out float vLocalZ;
out float vEmissiveMask;
out vec4 vInstColor;
out float vIsObstacle;
out float vPulse;

vec3 rotateY(vec3 v, float angle) {
    float c = cos(angle);
    float s = sin(angle);
    return vec3(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
}

vec3 applyTrackCurve(vec3 worldPos) {
    float dz = max(0.0, -(worldPos.z - uTrackParams.x));
    float dzNorm = dz * 0.01;
    worldPos.x += uTrackParams.y * dzNorm * dzNorm * 8.0;
    worldPos.y += uTrackParams.z * dzNorm * dzNorm * 4.5
                + sin(dz * 0.035 + uTimeParams.x) * uTrackParams.w;
    return worldPos;
}

void main() {
    float yaw = aInstExtra.x;
    vec3 localScaled = rotateY(aPos * aInstPosScale.w, yaw);
    vec3 world = aInstPosScale.xyz + localScaled;
    vLocalZ = world.z;
    vec3 bent = applyTrackCurve(world);

    vWorldPos = bent;
    vNormal = normalize(rotateY(aNormal, yaw));
    vEmissiveMask = aEmissiveMask;
    vInstColor = aInstColor;
    vIsObstacle = aInstExtra.y;
    vPulse = aInstExtra.z;
    gl_Position = uViewProj * vec4(bent, 1.0);
}
