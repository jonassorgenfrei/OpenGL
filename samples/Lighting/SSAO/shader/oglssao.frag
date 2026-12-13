#version 330 core

in vec2 TexCoord;
in vec2 ViewRay;
out float FragColor;

uniform sampler2D gPositionMap;
uniform sampler2D gDepthMap;
uniform bool gReconstructPosition;
uniform float gSampleRad;
uniform mat4 projection;

const int MAX_KERNEL_SIZE = 64;
uniform vec3 gKernel[MAX_KERNEL_SIZE];

// GLM's right-handed projection has clip.w = -view.z. Convert stored [0,1]
// depth to NDC first; OGLDev's left-handed formula has different signs.
float CalcViewZ(vec2 coords)
{
    float ndcZ = texture(gDepthMap, coords).r * 2.0 - 1.0;
    return -projection[3][2] / (ndcZ + projection[2][2]);
}

void main()
{
    if (gSampleRad <= 0.0 || texture(gDepthMap, TexCoord).r >= 1.0)
    {
        FragColor = 1.0;
        return;
    }
    vec3 pos;
    if (gReconstructPosition)
    {
        float viewZ = CalcViewZ(TexCoord);
        pos = vec3(ViewRay * -viewZ, viewZ);
    }
    else
        pos = texture(gPositionMap, TexCoord).xyz;

    float occlusion = 0.0;
    int validSamples = 0;
    for (int i = 0; i < MAX_KERNEL_SIZE; ++i)
    {
        // OGLDev's kernel already contains the spatial offsets. gSampleRad is
        // only the depth-range rejection threshold, not a kernel scale.
        vec3 samplePos = pos + gKernel[i];
        vec4 offset = projection * vec4(samplePos, 1.0);
        if (offset.w <= 0.0)
            continue;
        vec2 coords = offset.xy / offset.w * 0.5 + 0.5;
        if (any(lessThan(coords, vec2(0.0))) || any(greaterThan(coords, vec2(1.0))))
            continue;
        ++validSamples;
        if (texture(gDepthMap, coords).r >= 1.0)
            continue;
        float sampleDepth = gReconstructPosition ? CalcViewZ(coords) : texture(gPositionMap, coords).z;
        // Visible surfaces closer to the camera have a larger (less negative) Z.
        if (abs(pos.z - sampleDepth) < gSampleRad)
            occlusion += step(samplePos.z, sampleDepth);
    }
    // Off-screen samples contain no visibility information. Exclude them from
    // both the sum and divisor instead of treating them as fully visible.
    float visibility = validSamples > 0 ? 1.0 - occlusion / float(validSamples) : 1.0;
    FragColor = visibility * visibility;
}
