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
in vec4 vInstExtra;
in float vLocalZ;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 emissiveColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

vec3 safeNormalize(vec3 v) {
    float l = length(v);
    return (l > 1e-5) ? (v / l) : vec3(0.0, 1.0, 0.0);
}

float computeWindowGrid(vec2 uv, vec2 gridRes, out vec2 cellId) {
    vec2 winCoord = uv * gridRes;
    cellId = floor(winCoord);
    vec2 cell = fract(winCoord);
    vec2 fw = max(fwidth(winCoord), vec2(0.001));

    float wx = smoothstep(0.14 - fw.x, 0.14 + fw.x, cell.x)
             * (1.0 - smoothstep(0.86 - fw.x, 0.86 + fw.x, cell.x));
    float wy = smoothstep(0.20 - fw.y, 0.20 + fw.y, cell.y)
             * (1.0 - smoothstep(0.80 - fw.y, 0.80 + fw.y, cell.y));
    float aaFade = clamp(1.0 - max(fw.x, fw.y) * 0.72, 0.0, 1.0);
    return wx * wy * aaFade;
}

void main() {
    vec3 N = safeNormalize(vNormal);
    vec3 V = safeNormalize(uCameraPos.xyz - vWorldPos);
    float fresnel = pow(max(1.0 - max(dot(N, V), 0.0), 0.0001), 2.8);
    float overdrive = clamp(uEffectParams.x, 0.0, 1.0);

    vec3 primary = uPrimaryColor.rgb * vInstColor.rgb;
    vec3 secondary = uSecondaryColor.rgb * vInstColor.rgb;
    float emissiveScale = max(0.5, vInstColor.a);

    vec3 lit = vec3(0.0);
    vec3 glowOut = vec3(0.0);
    float dist = max(0.0, -vLocalZ);
    vec3 fogColor = mix(vec3(0.03, 0.03, 0.09), primary * 0.25, 0.35);

    if (vDrawMode < 0.5) {
        // Backdrop: Distant cyber mega-tower skyline
        if (vEmissiveMask < 0.5) {
            lit = vec3(0.018, 0.020, 0.048) + secondary * fresnel * 0.22;
        } else if (vEmissiveMask > 1.4) {
            float beacon = 1.15 + 0.55 * uAudioStats.w + 0.35 * uTimeParams.w;
            vec3 col = mix(primary, secondary, 0.5) * beacon;
            lit = col;
            glowOut = col;
        } else {
            vec2 cellId = vec2(0.0);
            float winMask = computeWindowGrid(vUv, vec2(32.0, 34.0), cellId);
            float floorNorm = clamp((cellId.y + 0.5) / 34.0, 0.0, 1.0);
            float litStep = 1.0 - smoothstep(vFftLevel - 0.06, vFftLevel + 0.03, floorNorm);
            float officeRnd = step(0.86, hash21(cellId + vec2(4.0, 9.0)));
            vec3 winCol = mix(secondary, primary, floorNorm) * (0.75 * litStep + 0.22 * officeRnd);
            lit = vec3(0.016, 0.018, 0.045) + winCol * winMask;
            glowOut = winCol * winMask * litStep * 0.75;
        }
    } else if (vDrawMode < 1.5) {
        // Secondary: Distant cyber laser pylons & horizon energy fins
        if (vEmissiveMask < 0.5) {
            lit = vec3(0.022, 0.024, 0.055) + secondary * fresnel * 0.35;
        } else {
            float scan = 0.75 + 0.25 * sin(vLocalPos.y * 1.4 - uTimeParams.z * 8.0);
            float energy = 1.05 + 0.65 * uAudioStats.y + 0.65 * uAudioStats.w + 0.35 * overdrive;
            vec3 laserCol = mix(secondary, primary, clamp(vUv.y, 0.0, 1.0)) * energy * scan;
            lit = laserCol;
            glowOut = laserCol * 1.10;
        }
    } else if (vDrawMode < 2.5) {
        // Corridor Prop: Towering skyscrapers with 32-band FFT analyzer window grids
        if (vEmissiveMask < 0.5) {
            // Rooftop cap / dark architectural armor
            vec3 L = safeNormalize(vec3(0.15, 0.65, -0.75));
            float ndl = max(dot(N, L), 0.0);
            lit = vec3(0.026, 0.028, 0.058) * (0.45 + 0.55 * ndl)
                + secondary * fresnel * 0.35;
            glowOut = vec3(0.0);
        } else if (vEmissiveMask <= 1.35) {
            // Skyscraper facade window grid (live 32-band FFT spectrum analyzer)
            vec2 cellId = vec2(0.0);
            float winMask = computeWindowGrid(vUv, vec2(8.0, 28.0), cellId);
            float floorNorm = clamp((cellId.y + 0.5) / 28.0, 0.0, 1.0);

            float eqLit = 1.0 - smoothstep(vFftLevel - 0.035, vFftLevel + 0.015, floorNorm);
            float peakBand = exp(-abs(floorNorm - vFftLevel) * 28.0);
            float sparseWindow = step(0.84, hash21(cellId + vec2(vInstExtra.y * 7.0, vInstExtra.z * 13.0)));

            vec3 barCol = mix(primary, secondary, clamp(floorNorm * 1.10, 0.0, 1.0));
            barCol = mix(barCol, vec3(1.0, 0.96, 0.85), peakBand * 0.55);

            float eqIntensity = (1.10 + 0.60 * vFftLevel + 0.45 * uTimeParams.w + 0.45 * overdrive) * emissiveScale;
            vec3 activeWin = barCol * eqLit * eqIntensity;
            vec3 dimOffice = mix(secondary, vec3(0.75, 0.88, 1.0), 0.35) * sparseWindow * 0.18;

            vec3 facadeBase = vec3(0.020, 0.022, 0.048) + secondary * fresnel * 0.22;
            lit = facadeBase + (activeWin + dimOffice) * winMask;
            glowOut = activeWin * winMask * 1.10;
        } else {
            // Spire beacon & corner vertical neon trim rails
            float pulse = (1.20 + 0.55 * vFftLevel + 0.40 * uTimeParams.w + 0.45 * overdrive) * emissiveScale;
            vec3 railCol = mix(secondary, primary, step(0.90, vUv.y));
            lit = railCol * pulse;
            glowOut = railCol * pulse * 1.15;
        }

        float fog = smoothstep(145.0, 218.0, dist);
        lit = mix(lit, fogColor, fog);
        glowOut *= (1.0 - fog);
    } else {
        // Corridor Aux Prop: Overhead glowing highway arches
        if (vEmissiveMask < 0.5) {
            vec3 L = safeNormalize(vec3(0.10, 0.70, -0.70));
            float ndl = max(dot(N, L), 0.0);
            lit = vec3(0.030, 0.032, 0.062) * (0.40 + 0.60 * ndl)
                + secondary * fresnel * 0.42;
            glowOut = vec3(0.0);
        } else {
            float wave = 0.5 + 0.5 * sin((uMapState.z - vInstExtra.z) * 6.2831853);
            float pulse = (1.15 + 0.65 * wave + 0.40 * uTimeParams.w + 0.45 * overdrive) * emissiveScale;
            vec3 archCol = mix(secondary, primary, 0.25 + 0.55 * wave);
            lit = archCol * pulse;
            glowOut = archCol * pulse * 1.15;
        }

        float fog = smoothstep(145.0, 218.0, dist);
        lit = mix(lit, fogColor, fog);
        glowOut *= (1.0 - fog);
    }

    fragColor = vec4(lit, 1.0);
    emissiveColor = vec4(glowOut, 1.0);
}
