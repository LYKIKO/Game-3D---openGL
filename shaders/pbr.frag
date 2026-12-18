#version 460 core
out vec4 FragColor;

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vTexCoords;
in vec4 vLightSpacePos;
in float vHeadFactor;

uniform sampler2D uShadowMap;
uniform sampler2D uAlbedoMap;
uniform sampler2D uOpacityMap;
uniform int uUseAlbedoMap;
uniform int uUseOpacityMap;
uniform int uHideHead;

uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform vec3 uAlbedo;
uniform vec4 uColorTint;
uniform float uAlphaCutoff;
uniform float uEmissive;
uniform float uMetallic;
uniform float uRoughness;
uniform vec3 uFogColor;
uniform float uFogDensity;

const float PI = 3.14159265359;

float DistributionGGX(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float denom = (NdotH * NdotH * (a2 - 1.0) + 1.0);
    return a2 / (PI * denom * denom + 0.0001);
}

float GeometrySchlickGGX(float NdotV, float roughness) {
    float r = (roughness + 1.0);
    float k = (r * r) / 8.0;
    return NdotV / (NdotV * (1.0 - k) + k);
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
    return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) *
           GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec3 FresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

float ShadowCalculation(vec4 fragPosLightSpace, vec3 N, vec3 L) {
    if (abs(fragPosLightSpace.w) < 0.00001) return 0.0;
    vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
    projCoords = projCoords * 0.5 + 0.5;
    if (projCoords.z > 1.0) return 0.0;

    float bias = max(0.0025 * (1.0 - dot(N, L)), 0.0005);
    float shadow = 0.0;
    vec2 texelSize = 1.0 / vec2(textureSize(uShadowMap, 0));
    for (int x = -2; x <= 2; ++x) {
        for (int y = -2; y <= 2; ++y) {
            float pcfDepth = texture(uShadowMap, projCoords.xy + vec2(x, y) * texelSize).r;
            shadow += (projCoords.z - bias > pcfDepth) ? 1.0 : 0.0;
        }
    }
    return shadow / 25.0;
}

void main() {
    if (uHideHead == 1 && vHeadFactor > 0.35) discard;

    vec3 albedo = uAlbedo * uColorTint.rgb;
    float alpha = uColorTint.a;

    if (uUseAlbedoMap == 1) {
        vec4 texSample = texture(uAlbedoMap, vTexCoords);
        albedo *= texSample.rgb;
        alpha *= texSample.a;
    }
    if (uUseOpacityMap == 1) {
        alpha *= texture(uOpacityMap, vTexCoords).r;
    }
    if (uAlphaCutoff > 0.0 && alpha < uAlphaCutoff) discard;

    vec3 N = length(vNormal) > 0.0001 ? normalize(vNormal) : vec3(0.0, 1.0, 0.0);
    if (!gl_FrontFacing) N = -N; // Double-sided lighting for foliage cards

    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 L = normalize(-uLightDir);
    vec3 H = normalize(V + L);

    vec3 F0 = mix(vec3(0.04), albedo, uMetallic);
    float NDF = DistributionGGX(N, H, uRoughness);
    float G   = GeometrySmith(N, V, L, uRoughness);
    vec3  F   = FresnelSchlick(max(dot(H, V), 0.0), F0);

    vec3 specular = (NDF * G * F) / (4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001);
    vec3 kD = (vec3(1.0) - F) * (1.0 - uMetallic);

    float NdotL = max(dot(N, L), 0.0);
    float shadow = ShadowCalculation(vLightSpacePos, N, L);

    vec3 ambient = vec3(0.24, 0.30, 0.38) * albedo;
    vec3 Lo = (kD * albedo / PI + specular) * uLightColor * NdotL * (1.0 - shadow);
    vec3 color = ambient + Lo + albedo * uEmissive;

    float dist = length(uCamPos - vWorldPos);
    float fogFactor = exp(-pow(dist * uFogDensity, 2.0));
    color = mix(uFogColor, color, clamp(fogFactor, 0.0, 1.0));

    color = (color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14);
    color = pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2));
    FragColor = vec4(color, clamp(alpha, 0.0, 1.0));
}