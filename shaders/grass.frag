#version 460 core
in vec3 vWorldPos;
in float vT;
in float vSide;
in float vDryness;
in float vMoisture;
in float vPatchNoise;
in vec3 vTint;
in vec3 vNormal;
in vec4 vLightPos;

uniform sampler2D uShadowMap;
uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform vec3 uFogColor;
uniform float uFogDensity;

out vec4 FragColor;

float shadowFactor(vec4 lp, float ndl) {
    vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
    if (p.z > 1.0) return 1.0;
    float bias = max(0.0014 * (1.0 - ndl), 0.0005);
    vec2 ts = 1.0 / vec2(textureSize(uShadowMap, 0));
    float lit = 0.0;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            lit += (p.z - bias > texture(uShadowMap, p.xy + vec2(x, y) * ts).r) ? 0.0 : 1.0;
    return lit / 9.0;
}

void main() {
    // Grounded, realistic natural grass palette (avoiding neon/cartoon green)
    vec3 rootCol   = vec3(0.06, 0.11, 0.025);
    vec3 midCol    = mix(vec3(0.11, 0.25, 0.045), vec3(0.16, 0.31, 0.06), vPatchNoise);
    vec3 tipCol    = mix(vec3(0.27, 0.42, 0.095), vec3(0.36, 0.47, 0.13), vPatchNoise);
    vec3 dryCol    = vec3(0.38, 0.32, 0.13);

    vec3 albedo = mix(rootCol, midCol, smoothstep(0.0, 0.48, vT));
    albedo = mix(albedo, tipCol, smoothstep(0.38, 1.0, vT));
    albedo = mix(albedo, dryCol, vDryness * (0.35 + 0.65 * vT));
    albedo *= vTint;

    // Subtle longitudinal blade vein micro-detail
    float vein = 0.92 + 0.08 * sin(vSide * 18.0);
    albedo *= vein;

    vec3 L = normalize(-uLightDir);
    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 n = normalize(vNormal);
    if (!gl_FrontFacing) n = -n;

    // Blend blade normal with upward hemisphere normal for soft meadow shading
    vec3 N = normalize(mix(vec3(0.0, 1.0, 0.0), n, 0.45));
    float ndl = max(dot(N, L), 0.0);
    float sh = shadowFactor(vLightPos, ndl);

    // Wrap diffuse so individual blades don't go harsh black in shade
    float wrapDiff = max((dot(N, L) + 0.45) / 1.45, 0.0);

    // Subsurface Scattering (sunlight glowing through blades when looking toward the sun)
    float backLit = pow(clamp(dot(V, -L), 0.0, 1.0), 3.0);
    float sss = backLit * (0.28 + 0.72 * vT) * (0.35 + 0.65 * sh);
    vec3 sssColor = vec3(0.36, 0.56, 0.10) * uLightColor * sss * 0.42;

    // Natural moisture/specular sheen (subtle, only on wetter patches and upper blades)
    vec3 H = normalize(L + V);
    float rough = mix(0.62, 0.34, vMoisture * vT);
    float specPow = exp2(10.0 * (1.0 - rough) + 1.0);
    float spec = pow(max(dot(N, H), 0.0), specPow) * (0.04 + 0.10 * vMoisture) * vT * sh;

    // Deep root ambient occlusion so blades sit naturally in the ground
    float ao = mix(0.28, 1.0, smoothstep(0.0, 0.85, vT));

    // Sky/ground hemisphere ambient
    vec3 skyAmb = vec3(0.26, 0.34, 0.46);
    vec3 groundAmb = vec3(0.14, 0.16, 0.11);
    vec3 amb = mix(groundAmb, skyAmb, N.y * 0.5 + 0.5) * 0.85;

    vec3 col = albedo * (amb + uLightColor * wrapDiff * sh * 0.32) * ao;
    col += sssColor * (1.0 - 0.5 * vDryness);
    col += uLightColor * spec;

    float dist = length(uCamPos - vWorldPos);
    float fog = 1.0 - exp(-uFogDensity * dist);
    col = mix(col, uFogColor, clamp(fog, 0.0, 1.0));

    FragColor = vec4(col, 1.0);
}