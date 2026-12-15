#version 300 es
precision highp float;

uniform sampler2D uSceneTex;
uniform sampler2D uBloomTex;
uniform vec4 uEffectValues; // x: bloomIntensity, y: overdriveFactor, z: hitFlashFactor, w: chromaticMax
uniform float uTime;
uniform float uAspect;

in vec2 vUv;
out vec4 fragColor;

vec3 acesFilmic(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

float hash11(float p) {
    p = fract(p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return fract(p);
}

void main() {
    vec2 centered = vUv - 0.5;
    float radial = length(centered);
    vec2 dir = (radial > 1e-4) ? (centered / radial) : vec2(0.0);

    float overdrive = clamp(uEffectValues.y, 0.0, 1.0);
    float hitFlash = clamp(uEffectValues.z, 0.0, 1.0);
    float caScale = clamp(overdrive * 0.65 + hitFlash * 1.0, 0.0, 1.0);
    vec2 caShift = dir * (uEffectValues.w * caScale * smoothstep(0.15, 0.72, radial));

    float r = texture(uSceneTex, clamp(vUv + caShift, 0.001, 0.999)).r;
    float g = texture(uSceneTex, vUv).g;
    float b = texture(uSceneTex, clamp(vUv - caShift, 0.001, 0.999)).b;
    vec3 sceneCol = vec3(r, g, b);

    vec3 bloomCol = texture(uBloomTex, vUv).rgb;
    float bloomWeight = uEffectValues.x * (1.0 + 0.35 * overdrive);
    vec3 hdr = sceneCol + bloomCol * bloomWeight;

    // Overdrive radial speed lines around peripheral viewport edges
    if (overdrive > 0.02) {
        vec2 aspectPos = vec2(centered.x * max(0.5, uAspect), centered.y);
        float angle = atan(aspectPos.y, aspectPos.x);
        float sector = floor(angle * 28.0);
        float streakRnd = hash11(sector + floor(uTime * 18.0) * 0.37);
        float streakShape = smoothstep(0.68, 0.98, streakRnd);
        float radialMask = smoothstep(0.38, 0.88, length(aspectPos));
        float angleFrac = abs(fract(angle * 28.0) - 0.5);
        float lineCore = 1.0 - smoothstep(0.05, 0.20, angleFrac);
        vec3 speedCol = mix(vec3(0.0, 0.94, 1.0), vec3(1.0, 0.0, 0.55), hash11(sector * 3.1));
        hdr += speedCol * streakShape * radialMask * lineCore * overdrive * 0.65;
    }

    // Subtle synthwave vignette + impact hit-flash edge pulse
    float vignette = 1.0 - smoothstep(0.45, 0.92, radial) * 0.28;
    hdr *= vignette;

    if (hitFlash > 0.01) {
        float border = smoothstep(0.28, 0.72, radial);
        hdr += vec3(1.15, 0.10, 0.05) * border * hitFlash * 0.75;
    }

    vec3 mapped = acesFilmic(hdr * 1.08);
    fragColor = vec4(mapped, 1.0);
}
