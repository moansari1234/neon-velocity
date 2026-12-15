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
in vec2 vUv;
in float vEmissiveMask;
in float vDrawMode;
in float vFftLevel;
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
    float fresnel = pow(max(1.0 - max(dot(N, V), 0.0), 0.0001), 2.5);
    float overdrive = clamp(uEffectParams.x, 0.0, 1.0);

    vec3 primary = uPrimaryColor.rgb * vInstColor.rgb;
    vec3 secondary = uSecondaryColor.rgb * vInstColor.rgb;
    float emissiveScale = max(0.5, vInstColor.a);

    vec3 lit = vec3(0.0);
    vec3 glowOut = vec3(0.0);
    float dist = max(0.0, -vLocalZ);
    vec3 fogColor = mix(vec3(0.22, 0.03, 0.28), uPrimaryColor.rgb * 0.42, 0.55);

    if (vDrawMode < 0.5) {
        // Backdrop: Distant mountain horizon arch + segmented sun corona frame
        if (vEmissiveMask > 1.3) {
            float segPulse = 0.85 + 0.55 * uAudioStats.x + 0.35 * uTimeParams.w + 0.30 * overdrive;
            vec3 gold = vec3(1.0, 0.84, 0.20);
            vec3 coronaCol = mix(primary, mix(gold, secondary, 0.25), clamp(vUv.y, 0.0, 1.0));
            lit = coronaCol * segPulse;
            glowOut = coronaCol * segPulse * 1.15;
        } else {
            float lineX = aaGridLine(vUv.x, 0.048);
            float lineY = aaGridLine(vUv.y, 0.048);
            float lineDiag = aaGridLine(vUv.x - vUv.y, 0.034);
            float wire = max(lineX, max(lineY, lineDiag * 0.85));

            float peakGrad = clamp(vLocalPos.y / 36.0, 0.0, 1.0);
            vec3 ridgeCol = mix(primary, secondary, 0.30 + 0.45 * peakGrad);
            float pulse = 0.90 + 0.45 * uAudioStats.y + 0.30 * uTimeParams.w;
            vec3 darkBody = vec3(0.022, 0.012, 0.058) + primary * 0.04 * (1.0 - peakGrad);
            lit = darkBody + ridgeCol * wire * pulse;
            glowOut = ridgeCol * wire * pulse * 0.95;
        }
    } else if (vDrawMode < 1.5) {
        // Secondary: 32-band horizon equalizer silhouettes
        float ledCoord = vUv.y * 16.0;
        float ledCell = abs(fract(ledCoord) - 0.5);
        float ledFw = max(fwidth(ledCoord), 0.002);
        float ledSeg = 1.0 - smoothstep(0.36 - ledFw, 0.36 + ledFw, ledCell);

        vec3 barGrad = mix(primary, secondary, clamp(vUv.y * 1.1, 0.0, 1.0));
        float capBoost = smoothstep(0.84, 1.0, vUv.y);
        barGrad = mix(barGrad, vec3(1.0, 0.95, 0.85), capBoost * 0.45);
        float intensity = (0.75 + 0.95 * vFftLevel + 0.35 * uTimeParams.w + 0.35 * overdrive) * (0.45 + 0.55 * ledSeg);

        lit = barGrad * intensity;
        glowOut = barGrad * intensity * 1.05;
    } else if (vDrawMode < 2.5) {
        // Corridor Prop: Stylized neon palm trees
        if (vEmissiveMask < 0.5) {
            vec3 L = safeNormalize(vec3(0.15, 0.55, -0.80));
            float ndl = max(dot(N, L), 0.0);
            lit = vec3(0.032, 0.020, 0.068) * (0.45 + 0.55 * ndl)
                + primary * fresnel * (0.45 + 0.30 * vFftLevel);
            glowOut = vec3(0.0);
        } else if (vEmissiveMask < 1.2) {
            float ringPulse = (1.10 + 0.50 * vFftLevel + 0.35 * uTimeParams.w) * emissiveScale;
            vec3 ringCol = secondary * ringPulse;
            lit = ringCol;
            glowOut = ringCol;
        } else {
            float tipBlend = clamp(vUv.x, 0.0, 1.0);
            float edge = smoothstep(0.30, 0.50, abs(vUv.y - 0.5));
            vec3 frondCol = mix(primary, secondary, tipBlend * 0.85);
            float pulse = (0.95 + 0.65 * vFftLevel + 0.40 * uTimeParams.w + 0.35 * overdrive) * emissiveScale;
            lit = frondCol * pulse * (0.85 + 0.40 * edge);
            glowOut = frondCol * pulse * (0.95 + 0.35 * edge);
        }

        float fog = smoothstep(145.0, 218.0, dist);
        lit = mix(lit, fogColor, fog);
        glowOut *= (1.0 - fog);
    } else {
        // Corridor Aux Prop: Seamless 29-unit wireframe mountain chunks
        float lineX = aaGridLine(vUv.x, 0.045);
        float lineY = aaGridLine(vUv.y, 0.045);
        float lineDiag = aaGridLine(vUv.x - vUv.y, 0.032);
        float wire = max(lineX, max(lineY, lineDiag * 0.85));

        float heightGrad = clamp(vLocalPos.y / 14.0, 0.0, 1.0);
        vec3 ridgeCol = mix(primary, secondary, 0.25 + 0.65 * heightGrad);
        float pulse = (0.85 + 0.55 * vFftLevel + 0.35 * uTimeParams.w + 0.35 * overdrive) * emissiveScale;

        lit = vec3(0.020, 0.014, 0.052) + ridgeCol * wire * pulse;
        glowOut = ridgeCol * wire * pulse * 1.05;

        float fog = smoothstep(160.0, 214.0, dist);
        lit = mix(lit, fogColor, fog);
        glowOut *= (1.0 - fog);
    }

    fragColor = vec4(lit, 1.0);
    emissiveColor = vec4(glowOut, 1.0);
}
