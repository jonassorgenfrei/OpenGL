#version 330 core
out vec4 fragmentColor;
in vec3 worldPosition;
in vec3 worldNormal;
uniform vec3 baseColor;
uniform vec3 lightDirection;
uniform vec3 lightIrradiance;
uniform mat4 lightMatrix;
uniform sampler2D rsmDepth;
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

float directVisibility(vec3 uvz, vec3 n)
{
    if (!shadows) return 1.0;
    // Receivers outside the light volume are handled in main().
    float cosine = clamp(dot(n, lightDirection), 0.0, 1.0);
    float slope = sqrt(1.0 - cosine * cosine) / max(cosine, 0.15);
    // Cover the PCF footprint on a sloped receiver, adapting to RSM resolution.
    float bias = max(2.0 * shadowTexelDepth * slope, 0.0003);
    vec2 texel = 1.0 / vec2(textureSize(rsmDepth, 0));
    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            vec2 uv = uvz.xy + vec2(x, y) * texel;
            // Outside the shadow map is unoccluded, not a repeated edge texel.
            float depth = any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))
                ? 1.0 : texture(rsmDepth, uv).r;
            visibility += uvz.z - bias <= depth ? 1.0 : 0.0;
        }
    return visibility / 9.0;
}

vec3 gatherIndirect(vec2 center, vec3 n)
{
    vec3 sum = vec3(0.0);
    for (int i = 0; i < sampleCount; ++i)
    {
        vec2 uv = center + radius * diskSamples[i];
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
        float geometry = max(dot(sourceNormal, direction), 0.0)
                       * max(dot(n, -direction), 0.0) / max(distanceSquared, 0.09);
        // Lambertian emitter: intensity = reflected flux / pi.
        sum += texture(rsmFlux, uv).rgb * geometry / Pi;
    }
    // Uniform-area disk quadrature: inverse UV density is pi*radius^2.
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
            indirect = indirectGain * gatherIndirect(uvz.xy, n);
    }
    vec3 linearColor = mode == 1 ? direct : mode == 2 ? indirect : direct + indirect;
    // All material and flux values stay linear until this final display step.
    vec3 mapped = linearColor / (vec3(1.0) + linearColor);
    fragmentColor = vec4(pow(mapped, vec3(1.0 / 2.2)), 1.0);
}
