#version 330 core
layout (location = 0) out vec4 directOut;
layout (location = 1) out vec4 indirectOut;
layout (location = 2) out vec4 positionOut;
layout (location = 3) out vec4 normalOut;
in vec3 worldPosition;
in vec3 worldNormal;
uniform vec3 baseColor;
uniform vec3 lightDirection;
uniform vec3 lightIrradiance;
uniform mat4 lightMatrix;
uniform sampler2D shadowDepth;
uniform sampler2D rsmPosition;
uniform sampler2D rsmNormal;
uniform sampler2D rsmFlux;
uniform vec2 diskSamples[128];
uniform int sampleCount;
uniform float radius; // In RSM UV, independent of texture resolution.
uniform float indirectGain;
uniform float shadowTexelDepth; // World texel width / light depth range.
uniform bool shadows;
uniform int mode; // 0 combined, 1 direct, 2 indirect.
const float Pi = 3.14159265359;

float compareDepth(ivec2 pixel, float receiverDepth)
{
    ivec2 size = textureSize(shadowDepth, 0);
    if (any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, size))) return 1.0;
    return receiverDepth <= texelFetch(shadowDepth, pixel, 0).r ? 1.0 : 0.0;
}

float bilinearVisibility(vec2 uv, float receiverDepth)
{
    // Interpolate comparison results, never interpolate occluder depths.
    vec2 pixel = uv * vec2(textureSize(shadowDepth, 0)) - 0.5;
    ivec2 base = ivec2(floor(pixel));
    vec2 f = fract(pixel);
    return mix(mix(compareDepth(base, receiverDepth), compareDepth(base + ivec2(1,0), receiverDepth), f.x),
               mix(compareDepth(base + ivec2(0,1), receiverDepth), compareDepth(base + ivec2(1,1), receiverDepth), f.x), f.y);
}

float directVisibility(vec3 uvz, vec3 n)
{
    if (!shadows) return 1.0;
    // Receivers outside the light volume are handled in main().
    float cosine = clamp(dot(n, lightDirection), 0.0, 1.0);
    float slope = sqrt(1.0 - cosine * cosine) / max(cosine, 0.15);
    // Cover the PCF footprint on a sloped receiver, adapting to shadow resolution.
    float bias = max(2.0 * shadowTexelDepth * slope, 0.0003);
    vec2 texel = 1.0 / vec2(textureSize(shadowDepth, 0));
    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            vec2 uv = uvz.xy + vec2(x, y) * texel;
            visibility += bilinearVisibility(uv, uvz.z - bias);
        }
    return visibility / 9.0;
}

mat2 sampleRotation()
{
    // Stratify rotation angles over 4x4 pixel groups and scramble each group.
    // The spatial filter can average these groups without diagonal hatching.
    uvec2 pixel = uvec2(gl_FragCoord.xy);
    uvec2 group = pixel >> 2u;
    uint state = group.x * 747796405u + group.y * 2891336453u + 277803737u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    word = (word >> 22u) ^ word;
    uvec2 local = pixel & 3u;
    uint rank = ((local.x ^ local.y) & 1u) * 8u + (local.y & 1u) * 4u
              + (((local.x ^ local.y) >> 1u) & 1u) * 2u + (local.y >> 1u);
    rank ^= word & 15u;
    float angle = 2.0 * Pi * fract((float(rank) + 0.5) / 16.0
                               + float(word & 0x00ffffffu) / 16777216.0);
    return mat2(cos(angle), sin(angle), -sin(angle), cos(angle));
}

vec3 gatherIndirect(vec2 center, vec3 receiverNormal)
{
    vec3 sum = vec3(0.0);
    mat2 rotation = sampleRotation();
    for (int i = 0; i < sampleCount; ++i)
    {
        vec2 uv = center + radius * rotation * diskSamples[i];
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) continue;
        // Nearest sampling preserves coherent position/normal/flux records.
        vec4 source = texture(rsmPosition, uv);
        if (source.a == 0.0) continue;
        vec3 delta = worldPosition - source.xyz;
        float distanceSquared = dot(delta, delta);
        // Suppress the singularity where a receiver approaches a pixel light.
        // This intentionally softens contact bounce within 0.3 world units.
        if (distanceSquared < 0.000001) continue;
        vec3 direction = delta * inversesqrt(distanceSquared);
        vec3 sourceNormal = texture(rsmNormal, uv).xyz;
        // Both surfaces must face each other. The RSM cannot tell whether
        // another object blocks the path between them (secondary visibility).
        float emitterCosine = max(dot(sourceNormal, direction), 0.0);
        float receiverCosine = max(dot(receiverNormal, -direction), 0.0);
        float geometry = emitterCosine * receiverCosine / max(distanceSquared, 0.09);
        // Lambertian emitter: intensity = reflected flux / pi.
        // Radius is sampled uniformly rather than uniformly in disk area.
        // The inverse-density factor 2*r preserves power while favoring nearby lights.
        sum += texture(rsmFlux, uv).rgb * geometry / Pi * (2.0 * length(diskSamples[i]));
    }
    // Radial importance sampling: the 2*r above completes the disk Jacobian.
    // Convert that UV area to texels because flux is stored PER TEXEL.
    // Empty and out-of-map samples contribute zero; never renormalize them.
    vec2 size = vec2(textureSize(rsmFlux, 0));
    float weight = Pi * radius * radius * size.x * size.y / float(sampleCount);
    return (baseColor / Pi) * sum * weight;
}

void main()
{
    vec3 n = normalize(worldNormal);
    vec4 lightClip = lightMatrix * vec4(worldPosition, 1.0);
    vec3 uvz = lightClip.xyz / lightClip.w * 0.5 + 0.5;
    bool inside = all(greaterThanEqual(uvz, vec3(0.0))) && all(lessThanEqual(uvz, vec3(1.0)));
    // The directional light is limited to this demonstration's RSM volume.
    vec3 direct = vec3(0.0), indirect = vec3(0.0);
    if (inside)
    {
        direct = baseColor / Pi * lightIrradiance
               * max(dot(n, lightDirection), 0.0) * directVisibility(uvz, n);
        if (mode != 1 && indirectGain > 0.0)
            indirect = gatherIndirect(uvz.xy, n);
    }
    // Keep direct light and geometry separate so only indirect light is filtered.
    directOut = vec4(direct, 1.0);
    indirectOut = vec4(indirect, 1.0);
    positionOut = vec4(worldPosition, 1.0);
    normalOut = vec4(n, 1.0);
}
