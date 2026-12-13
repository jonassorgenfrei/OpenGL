#version 430 core
in vec3 worldPosition, worldNormal;
out vec4 fragColor;
uniform sampler3D radiance, materials;
uniform vec3 volumeMin, lightDirection, lightColor, baseColor;
uniform float volumeSize, emission, giStrength;
uniform int resolution, mode;

bool outside(vec3 uv) { return any(lessThan(uv, vec3(0))) || any(greaterThanEqual(uv, vec3(1))); }

float shadow(vec3 uv, vec3 n)
{
    float cell = 1.0 / float(resolution);
    vec3 p = uv + n * cell * 1.8;
    for (int i = 0; i < 256; ++i)
    {
        p += lightDirection * cell * 0.75;
        if (outside(p)) break;
        if (textureLod(materials, p, 0).a > 0.5) return 0.0;
    }
    return 1.0;
}

vec4 traceCone(vec3 origin, vec3 direction)
{
    float cell = 1.0 / float(resolution);
    float distance = cell * 1.5;
    vec4 sum = vec4(0);
    // Fixed cone aperture: diameter grows linearly with travel distance.
    // A diameter of 2^m cells selects mip m of the radiance/opacity volume.
    for (int step = 0; step < 48 && sum.a < 0.98; ++step)
    {
        float diameter = max(cell, distance * 0.9);
        vec3 p = origin + direction * distance;
        if (outside(p)) break;
        float lod = log2(diameter / cell);
        vec4 sampleValue = textureLod(radiance, p, lod);
        // Front-to-back composition: the remaining transmittance weights both
        // reflected light and occlusion from farther samples.
        sum += (1.0 - sum.a) * sampleValue;
        distance += diameter * 0.5;
    }
    return sum;
}

void main()
{
    vec3 n = normalize(worldNormal);
    vec3 uv = (worldPosition - volumeMin) / volumeSize;
    vec3 helper = abs(n.y) < 0.99 ? vec3(0,1,0) : vec3(1,0,0);
    vec3 tangent = normalize(cross(helper, n));
    vec3 bitangent = cross(n, tangent);
    vec3 incoming = vec3(0);
    float occlusion = 0.0;
    // Five coarse cosine-weighted hemisphere samples. Four tilted cones each
    // weigh 1/6 and the normal cone weighs 1/3; weights sum to one.
    if (mode != 1)
    {
        vec3 origin = uv + n * (1.8 / float(resolution));
        for (int i = 0; i < 5; ++i)
        {
            vec3 direction = n;
            float weight = 1.0 / 3.0;
            if (i > 0)
            {
                float angle = float(i - 1) * 1.57079633;
                direction = normalize(n * 0.65 + (tangent * cos(angle) + bitangent * sin(angle)) * 0.76);
                weight = 1.0 / 6.0;
            }
            vec4 cone = traceCone(origin, direction);
            incoming += cone.rgb * weight;
            occlusion += cone.a * weight;
        }
    }
    // Cosine-weighted gather approximates irradiance/pi, cancelling the pi
    // in the receiver's diffuse BRDF. There is deliberately no constant ambient.
    vec3 indirect = baseColor * incoming * giStrength;
    vec3 direct = vec3(0);
    float cosine = max(dot(n, lightDirection), 0.0);
    if (mode <= 1 && cosine > 0.0)
        direct = baseColor * lightColor * cosine * shadow(uv, n) / 3.14159265;
    vec3 color = baseColor * emission;
    if (mode == 0) color += direct + indirect;
    else if (mode == 1) color += direct;
    else if (mode == 2) color = indirect;
    else color = vec3(1.0 - occlusion);
    color = color / (1.0 + color);
    fragColor = vec4(pow(max(color, vec3(0)), vec3(1.0 / 2.2)), 1.0);
}
