#version 430 core
in vec3 worldPosition, worldNormal;
out vec4 fragColor;
uniform sampler3D radiance;
uniform sampler2D rsmDepth, rsmRadiance;
uniform mat4 lightSpaceMatrix;
uniform vec3 cameraPosition;
uniform float roughness;
uniform vec3 volumeMin, lightDirection, lightColor, baseColor;
uniform float volumeSize, emission, giStrength;
uniform int resolution, mode;

bool outside(vec3 uv) { return any(lessThan(uv, vec3(0))) || any(greaterThanEqual(uv, vec3(1))); }

float visibility(vec3 normal)
{
    vec4 clip = lightSpaceMatrix * vec4(worldPosition, 1.0);
    vec3 projected = clip.xyz / clip.w * 0.5 + 0.5;
    // Compare before filtering so a depth discontinuity stays a shadow edge.
    // The light projection is orthographic. Its transformed surface normal
    // gives the change in depth per unit of shadow-map UV.
    vec3 lightNormal = transpose(inverse(mat3(lightSpaceMatrix))) * normal;
    vec2 slope = -lightNormal.xy / lightNormal.z;
    vec2 size = vec2(textureSize(rsmDepth, 0));
    vec2 pixel = projected.xy * size - 0.5;
    float receiverBias = 0.5 * dot(abs(slope), 1.0 / size) + 0.00001;

    float visible = 0.0;
    for (int y = 0; y < 2; ++y)
    for (int x = 0; x < 2; ++x)
    {
        ivec2 tap = ivec2(floor(pixel)) + ivec2(x, y);
        vec2 offset = vec2(tap) - pixel;
        float receiverDepth = projected.z + dot(slope, offset / size);
        // At shared edges allow for the steeper of the two faces.
        float bias = max(receiverBias, texelFetch(rsmRadiance, tap, 0).a);
        float depth = texelFetch(rsmDepth, tap, 0).r;
        vec2 weight = 1.0 - abs(offset);
        if (receiverDepth - bias <= depth)
            visible += weight.x * weight.y;
    }
    return visible;
}

vec4 traceCone(vec3 origin, vec3 direction, float diameterSlope)
{
    float cell = 1.0 / float(resolution);
    float distance = cell * 1.5;
    vec4 sum = vec4(0);
    // For a given aperture, diameter grows linearly with travel distance.
    // A diameter of 2^m cells selects mip m of the radiance/opacity volume.
    for (int step = 0; step < 48 && sum.a < 0.98; ++step)
    {
        float diameter = max(cell, distance * diameterSlope);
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
    if (mode != 1 && mode != 4)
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
            vec4 cone = traceCone(origin, direction, 0.9);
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
        direct = baseColor * lightColor * cosine * visibility(n) / 3.14159265;
    vec3 color = baseColor * emission;
    if (mode == 0) color += direct + indirect;
    else if (mode == 1) color += direct;
    else if (mode == 2) color = indirect;
    else if (mode == 3) color = vec3(1.0 - occlusion);
    else
    {
        // A single cone follows the reflection direction. Rougher surfaces
        // spread the reflected lobe over a larger footprint.
        vec3 reflected = reflect(normalize(worldPosition - cameraPosition), n);
        vec3 origin = uv + n * (1.8 / float(resolution));
        color = traceCone(origin, reflected, mix(0.08, 0.9, roughness)).rgb;
    }
    color = color / (1.0 + color);
    fragColor = vec4(pow(max(color, vec3(0)), vec3(1.0 / 2.2)), 1.0);
}
