#version 410 core
out vec4 FragColor;
in vec3 worldPos;
in vec3 normal;

struct Light
{
    vec3 position;
    vec3 normal;
    vec3 intensity;
};

layout (std140) uniform LightBlock
{
    Light lights[193]; // Primary source plus up to 192 first hits.
};
uniform int lightCount;
uniform samplerCubeArray shadowMaps;
uniform float farPlane;
uniform vec3 baseColor;
uniform int mode;
uniform bool vplShadows;
uniform bool softenVPLs;
uniform float vplRadius;
uniform bool marker;

vec3 irradiance(int i, vec3 N)
{
    vec3 toLight = lights[i].position - worldPos;
    float distanceSquared = dot(toLight, toLight);
    float distanceToLight = sqrt(distanceSquared);
    vec3 L = toLight / max(distanceToLight, 0.0001);

    // The receiver faces L. The emitter faces the opposite direction.
    // Only the primary point light radiates equally in all directions.
    float receiver = max(dot(N, L), 0.0);
    float emitter = i == 0 ? 1.0 : max(dot(lights[i].normal, -L), 0.0);
    if (receiver * emitter == 0.0) return vec3(0.0);

    if (i == 0 || vplShadows)
    {
        // The array index selects a whole cubemap. Look from that light
        // toward this fragment and compare distances in world units.
        float closest = texture(shadowMaps, vec4(-L, float(i))).r * farPlane;
        const float bias = 0.005;
        if (distanceToLight - bias > closest) return vec3(0.0);
    }

    // Keep the original 0.4-unit distance clamp for the primary light
    // and the comparison view. Adding r^2 removes the sharp transition
    // at the clamp and reduces peaks near individual VPLs.
    float denominator = max(distanceSquared, 0.16);
    if (i != 0 && softenVPLs)
        denominator = distanceSquared + vplRadius * vplRadius;
    return lights[i].intensity * receiver * emitter / denominator;
}

void main()
{
    if (marker)
    {
        FragColor = vec4(baseColor, 1.0);
        return;
    }

    vec3 N = normalize(normal);
    vec3 incoming = vec3(0.0);
    if (mode != 2) incoming += irradiance(0, N);
    if (mode != 1)
        for (int i = 1; i < lightCount; ++i)
            incoming += irradiance(i, N);

    // Apply the receiver's diffuse BRDF once, then map to display values.
    vec3 color = baseColor * incoming / 3.14159265;
    color = color / (color + vec3(1.0));
    FragColor = vec4(pow(color, vec3(1.0 / 2.2)), 1.0);
}
