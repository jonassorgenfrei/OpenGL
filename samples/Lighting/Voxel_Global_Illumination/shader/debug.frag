#version 430 core
in vec2 uv;
out vec4 fragColor;
uniform sampler3D radiance, materials;
uniform mat4 inverseViewProjection;
uniform vec3 cameraPosition, volumeMin;
uniform float volumeSize, slice;
uniform int resolution, debugMode, mip;

void main()
{
    vec4 value = vec4(0);
    if (debugMode == 2)
    {
        // Horizontal XZ slice; row up points toward the back of the room.
        value = textureLod(radiance, vec3(uv.x, slice, 1.0 - uv.y), float(mip));
    }
    else
    {
        vec4 farPoint = inverseViewProjection * vec4(uv * 2.0 - 1.0, 1, 1);
        vec3 origin = (cameraPosition - volumeMin) / volumeSize;
        vec3 direction = normalize(farPoint.xyz / farPoint.w - cameraPosition);
        // Slab intersection starts rays at the volume even for outside cameras.
        vec3 safeDirection = mix(vec3(1e-6), direction, greaterThan(abs(direction), vec3(1e-6)));
        vec3 inv = 1.0 / safeDirection;
        vec3 a = -origin * inv, b = (vec3(1) - origin) * inv;
        vec3 nearT = min(a, b), farT = max(a, b);
        float first = max(0.0, max(nearT.x, max(nearT.y, nearT.z)));
        float last = min(farT.x, min(farT.y, farT.z));
        float cell = 1.0 / float(resolution);
        // Exact base-voxel appearance is useful next to the filtered mip slice.
        for (int i = 0; i < 512; ++i)
        {
            float t = first + (float(i) + 0.5) * cell * 0.5;
            if (t > last || value.a > 0.98) break;
            vec3 p = origin + direction * t;
            if (any(lessThan(p, vec3(0))) || any(greaterThanEqual(p, vec3(1)))) continue;
            ivec3 cellIndex = ivec3(p * float(resolution));
            vec4 sampleValue = debugMode == 0 ? texelFetch(materials, cellIndex, 0)
                                              : texelFetch(radiance, cellIndex, 0);
            value += (1.0 - value.a) * sampleValue;
        }
    }
    vec3 color = value.rgb;
    if (debugMode != 0) color = color / (1.0 + color);
    color += (1.0 - value.a) * vec3(0.025, 0.035, 0.05);
    fragColor = vec4(pow(max(color, vec3(0)), vec3(1.0 / 2.2)), 1);
}
