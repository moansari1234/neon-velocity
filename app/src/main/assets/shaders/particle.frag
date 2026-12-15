#version 300 es
precision highp float;

in vec2 vQuadUv;
in vec4 vColor;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 emissiveColor;

void main() {
    float r2 = dot(vQuadUv, vQuadUv);
    if (r2 > 1.0) {
        discard;
    }

    float falloff = exp(-r2 * 4.2) * (1.0 - r2);
    float hotCore = exp(-r2 * 13.0) * 0.75;
    vec3 rgb = (vColor.rgb * falloff + mix(vColor.rgb, vec3(1.0), 0.65) * hotCore) * vColor.a;

    fragColor = vec4(rgb, 1.0);
    emissiveColor = vec4(rgb * 1.15, 1.0);
}
