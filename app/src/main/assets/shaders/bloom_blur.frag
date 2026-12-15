#version 300 es
precision highp float;

uniform sampler2D uTexture;
uniform vec2 uTexelStep;

in vec2 vUv;
out vec4 fragColor;

void main() {
    // Separable 9-tap Gaussian filter
    const float w0 = 0.2270270;
    const float w1 = 0.1945946;
    const float w2 = 0.1216216;
    const float w3 = 0.0540541;
    const float w4 = 0.0162162;

    vec3 sum = texture(uTexture, vUv).rgb * w0;
    sum += (texture(uTexture, vUv + uTexelStep * 1.0).rgb +
            texture(uTexture, vUv - uTexelStep * 1.0).rgb) * w1;
    sum += (texture(uTexture, vUv + uTexelStep * 2.0).rgb +
            texture(uTexture, vUv - uTexelStep * 2.0).rgb) * w2;
    sum += (texture(uTexture, vUv + uTexelStep * 3.0).rgb +
            texture(uTexture, vUv - uTexelStep * 3.0).rgb) * w3;
    sum += (texture(uTexture, vUv + uTexelStep * 4.0).rgb +
            texture(uTexture, vUv - uTexelStep * 4.0).rgb) * w4;

    fragColor = vec4(sum, 1.0);
}
