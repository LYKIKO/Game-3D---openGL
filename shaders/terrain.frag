#version 460 core
in vec3 vWorld;
in vec3 vNormal;
in float vGrass;
in vec4 vLightPos;

uniform sampler2D uShadowMap;
uniform vec3 uCamPos;
uniform vec3 uLightDir;     // direction the light travels (pointing down)
uniform vec3 uLightColor;
uniform vec3 uFogColor;
uniform float uFogDensity;

out vec4 FragColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i), b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0)), d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
float fbm(vec2 p) {
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; ++i) { v += a * vnoise(p); p *= 2.03; a *= 0.5; }
    return v;
}

float shadowFactor(vec4 lp, float ndl) {
    vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
    if (p.z > 1.0) return 1.0;
    float bias = max(0.0012 * (1.0 - ndl), 0.0004);
    vec2 ts = 1.0 / vec2(textureSize(uShadowMap, 0));
    float lit = 0.0;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            lit += (p.z - bias > texture(uShadowMap, p.xy + vec2(x, y) * ts).r) ? 0.0 : 1.0;
    return lit / 9.0;
}

void main() {
    vec3 N = normalize(vNormal);
    float slope = 1.0 - N.y;                       // 0 flat .. 1 vertical (matches grass.vert)

    float n1 = fbm(vWorld.xz * 0.16);
    float n2 = fbm(vWorld.xz * 0.65 + 17.0);
    float dry = smoothstep(0.55, 0.85, fbm(vWorld.xz * 0.14 + 31.7));

    vec3 lushGrass = mix(vec3(0.09, 0.21, 0.038), vec3(0.16, 0.30, 0.06), n1);
    vec3 dryGrass  = vec3(0.28, 0.24, 0.10);
    vec3 grassCol  = mix(lushGrass, dryGrass, dry * 0.55);

    vec3 dirtCol   = vec3(0.20, 0.14, 0.09) * (0.80 + 0.35 * n2);
    vec3 rockCol   = vec3(0.32, 0.31, 0.30) * (0.75 + 0.5 * fbm(vWorld.xz * 0.6));
    vec3 snowCol   = vec3(0.92, 0.94, 0.98);

    float grassAmt = vGrass * (1.0 - smoothstep(0.28, 0.52, slope));
    vec3 albedo = mix(dirtCol, grassCol, grassAmt);
    albedo = mix(albedo, rockCol, smoothstep(0.28, 0.50, slope));
    float snowAmt = smoothstep(28.0, 36.0, vWorld.y + n1 * 5.0) * (1.0 - smoothstep(0.38, 0.62, slope));
    albedo = mix(albedo, snowCol, snowAmt);

    vec3 L = normalize(-uLightDir);
    float ndl = max(dot(N, L), 0.0);
    float sh = shadowFactor(vLightPos, ndl);
    vec3 amb = mix(vec3(0.14, 0.16, 0.11), vec3(0.26, 0.34, 0.46), N.y * 0.5 + 0.5) * 0.85;
    vec3 col = albedo * (amb + uLightColor * ndl * sh * 0.32);

    float dist = length(uCamPos - vWorld);
    float fog = 1.0 - exp(-uFogDensity * dist);
    col = mix(col, uFogColor, clamp(fog, 0.0, 1.0));
    FragColor = vec4(col, 1.0);
}