#version 460 core
layout(location = 0) in vec3 aBlade;  // x = side (-1..1), y = height fraction (0..1), z = blade index
layout(location = 1) in float aRidge; // 0 = edge, 1 = center V-ridge

uniform mat4 uView;
uniform mat4 uProjection;
uniform mat4 uLightSpaceMatrix;
uniform sampler2D uTerrainTex;        // R = height, G = grass density, B = slope, A = per-vertex blade height
uniform sampler2D uGrassWindTex;      // R = per-vertex wind strength
uniform float uTerrainSize;
uniform float uTerrainRes;
uniform vec3 uCamPos;
uniform vec3 uPlayerPos;
uniform float uTime;
uniform float uDrawDist;
uniform float uCellSize;
uniform int uPatchCells;

out vec3 vWorldPos;
out float vT;
out float vSide;
out float vDryness;
out float vMoisture;
out float vPatchNoise;
out vec3 vTint;
out vec3 vNormal;
out vec4 vLightPos;

uint pcg(uint v) {
    uint state = v * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}
float rnd(uint seed) { return float(pcg(seed)) / 4294967295.0; }

float hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.23);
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
    for (int i = 0; i < 3; ++i) { v += a * vnoise(p); p *= 2.07; a *= 0.5; }
    return v;
}

void main() {
    int id = gl_InstanceID;
    int ix = id % uPatchCells;
    int iz = id / uPatchCells;
    ivec2 snap = ivec2(floor(uCamPos.xz / uCellSize));
    ivec2 cell = snap + ivec2(ix, iz) - ivec2(uPatchCells / 2);

    // Cell seed (shared by tuft) + blade seed (unique per blade)
    uint cellSeed = pcg(uint(cell.x + 100000)) ^ pcg(uint(cell.y + 100000) * 3u + 7u);
    uint s = cellSeed ^ pcg(uint(aBlade.z) * 19u + 13u);

    // Tuft center with strong organic jitter (eliminates grid pattern)
    vec2 tuftXZ = (vec2(cell) + vec2(rnd(cellSeed), rnd(cellSeed + 1u))) * uCellSize;
    // Individual blade offset inside the tuft clump
    float spreadAng = rnd(s) * 6.2831853;
    float spreadRad = sqrt(rnd(s + 1u)) * 0.09;
    vec2 xz = tuftXZ + vec2(cos(spreadAng), sin(spreadAng)) * spreadRad;

    float dist = distance(xz, uCamPos.xz);
    float fade = 1.0 - smoothstep(uDrawDist * 0.58, uDrawDist, dist);

    vec2 g = (xz + 0.5 * uTerrainSize) / uTerrainSize * (uTerrainRes - 1.0);
    bool inside = g.x >= 0.0 && g.y >= 0.0 && g.x <= uTerrainRes - 1.0 && g.y <= uTerrainRes - 1.0;
    vec2 uv = (g + 0.5) / uTerrainRes;
    vec4 td = textureLod(uTerrainTex, uv, 0.0);
    float localWind   = max(0.0, textureLod(uGrassWindTex, uv, 0.0).r);
    float localHeight = max(0.1, td.a);

    float clumpNoise = fbm(xz * 0.22);
    float dryNoise   = fbm(xz * 0.14 + 31.7);
    float slopeAtten = 1.0 - smoothstep(0.28, 0.52, td.b);
    float keep = td.g * slopeAtten * fade * mix(0.68, 1.0, clumpNoise);

    if (!inside || rnd(s + 2u) > keep) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        vWorldPos = vec3(0.0); vT = 0.0; vSide = 0.0; vDryness = 0.0; vMoisture = 0.0;
        vPatchNoise = 0.0; vTint = vec3(1.0); vNormal = vec3(0.0, 1.0, 0.0); vLightPos = vec4(0.0);
        return;
    }

    float t = aBlade.y;
    float yaw = rnd(s + 3u) * 6.2831853;
    vec2 sideDir = vec2(cos(yaw), sin(yaw));
    vec2 faceDir = vec2(-sideDir.y, sideDir.x);

    // Per-vertex painted blade height
    float tallPatch = smoothstep(0.32, 0.78, clumpNoise);
    float height = 0.34 * localHeight
                 * mix(0.45, 1.15, rnd(s + 4u))
                 * mix(0.62, 1.38, tallPatch)
                 * mix(0.35, 1.0, fade);

    // Fine realistic blade width tapering smoothly to a sharp tip
    float baseWidth = 0.014 * (0.70 + 0.65 * rnd(s + 5u));
    float taper = pow(1.0 - t, 0.72);
    float halfW = baseWidth * taper;

    // Slight natural curve / droop
    float leanAng = rnd(s + 6u) * 6.2831853;
    vec2 lean = vec2(cos(leanAng), sin(leanAng)) * (0.14 + 0.30 * rnd(s + 7u));

    // Layered natural wind scaled by per-vertex painted wind strength
    float gustField = 0.5 + 0.5 * sin(uTime * 0.55 + xz.x * 0.09 - xz.y * 0.06);
    float w1 = sin(uTime * 1.65 + xz.x * 0.42 + xz.y * 0.28);
    float w2 = sin(uTime * 3.10 + xz.x * 1.25 + xz.y * 0.85) * 0.32;
    float flutter = sin(uTime * 5.6 + rnd(s + 8u) * 6.2831853) * 0.04;
    vec2 windDir = normalize(vec2(0.84, 0.54));
    float windAmp = (w1 * 0.65 + w2 + flutter) * (0.35 + 0.95 * gustField);
    vec2 bend = windDir * (windAmp * 0.30 + 0.10) * localWind + lean;

    // Smooth character push / trample interaction
    vec2 away = xz - uPlayerPos.xz;
    float dp = length(away);
    float push = 1.0 - smoothstep(0.0, 1.15, dp);
    push = push * push;
    bend += (away / max(dp, 0.001)) * push * 1.15;
    height *= 1.0 - 0.38 * push;

    // Quadratic bend along blade height
    float bt = t * t;
    vec2 bendXZ = bend * height * bt;
    float bendLen = length(bendXZ);

    // 3D V-ridge offset so each blade catches sunlight on one half and shade on the other
    float ridgeDepth = aRidge * halfW * 0.42;

    vec3 p = vec3(xz.x, td.r, xz.y);
    p.xz += sideDir * aBlade.x * halfW;
    p.xz += faceDir * ridgeDepth;
    p.xz += bendXZ;
    p.y  += max(height * t - bendLen * 0.45, 0.0);

    // Analytic curved normal tilted slightly sideways along the V-ridge
    vec3 tangent = normalize(vec3(bend.x * height * 2.0 * t, height, bend.y * height * 2.0 * t));
    vec3 ridgeTilt = vec3(sideDir.x, 0.0, sideDir.y) * (aBlade.x * 0.48);
    vec3 n = normalize(vec3(faceDir.x, 0.0, faceDir.y) + ridgeTilt - tangent * 0.25);

    vWorldPos   = p;
    vT          = t;
    vSide       = aBlade.x;
    vDryness    = smoothstep(0.55, 0.85, dryNoise) * mix(0.25, 1.0, rnd(s + 9u));
    vMoisture   = smoothstep(0.55, 0.90, fbm(xz * 0.18 + 9.2)) * (0.4 + 0.6 * rnd(s + 10u));
    vPatchNoise = clumpNoise;
    vTint       = mix(vec3(0.84, 0.96, 0.78), vec3(1.12, 1.05, 0.82), rnd(s + 11u));
    vNormal     = n;
    vLightPos   = uLightSpaceMatrix * vec4(p, 1.0);

    gl_Position = uProjection * uView * vec4(p, 1.0);
}