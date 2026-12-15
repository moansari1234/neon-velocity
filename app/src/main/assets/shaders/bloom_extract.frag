#version 300 es
precision highp float;

uniform sampler2D uEmissiveTex;
uniform vec2 uTexelSize;
uniform float uThreshold;

in vec2 vUv;
out vec4 fragColor;

void main() {
    // 4-tap box downsample from full-res emissive mask to quarter-res bloom buffer
    vec2 d = uTexelSize * 0.5;
    vec3 c0 = texture(uEmissiveTex, vUv + vec2(-d.x, -d.y)).rgb;
    vec3 c1 = texture(uEmissiveTex, vUv + vec2( d.x, -d.y)).rgb;
    vec3 c2 = texture(uEmissiveTex, vUv + vec2(-d.x,  d.y)).rgb;
    vec3 c3 = texture(uEmissiveTex, vUv + vec2( d.x,  d.y)).rgb;
    vec3 col = 0.25 * (c0 + c1 + c2 + c3);

    float luma = max(col.r, max(col.g, col.b));
    float softKnee = 0.25;
    float rq = clamp(luma - uThreshold + softKnee, 0.0, 2.0 * softKnee);
    rq = (rq * rq) / (4.0 * softKnee + 1e-4);
    float weight = max(rq, luma - uThreshold) / max(luma, 1e-4);

    fragColor = vec4(col * max(0.0, weight), 1.0);
}
