#version 330 core

in vec2 TexCoord;
in vec2 ViewRay;
out float FragColor;

uniform sampler2D gPositionMap;
uniform sampler2D gDepthMap;
uniform bool gReconstructPosition;
uniform bool gFixSelfOcclusion;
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

bool ReadNeighbor(vec2 coords, out vec3 position)
{
    position = vec3(0.0);
    if (any(lessThan(coords, vec2(0.0))) || any(greaterThan(coords, vec2(1.0))))
        return false;
    if (texture(gDepthMap, coords).r >= 1.0)
        return false;
    if (gReconstructPosition)
    {
        float z = CalcViewZ(coords);
        vec2 ray = (coords * 2.0 - 1.0) / vec2(projection[0][0], projection[1][1]);
        position = vec3(ray * -z, z);
    }
    else
        position = texture(gPositionMap, coords).xyz;
    return true;
}

vec3 SurfaceNormal(vec3 position, out float pixelDepthTolerance)
{
    pixelDepthTolerance = 0.0;
    vec2 texel = 1.0 / vec2(textureSize(gDepthMap, 0));
    vec3 left, right, down, up;
    bool hasLeft = ReadNeighbor(TexCoord - vec2(texel.x, 0.0), left);
    bool hasRight = ReadNeighbor(TexCoord + vec2(texel.x, 0.0), right);
    bool hasDown = ReadNeighbor(TexCoord - vec2(0.0, texel.y), down);
    bool hasUp = ReadNeighbor(TexCoord + vec2(0.0, texel.y), up);
    vec3 facingCamera = normalize(-position);
    if ((!hasLeft && !hasRight) || (!hasDown && !hasUp))
        return facingCamera;

    // Choose the smaller depth jump to avoid crossing silhouettes and corners.
    vec3 dx = hasLeft && (!hasRight || abs(position.z - left.z) < abs(right.z - position.z))
        ? position - left : right - position;
    vec3 dy = hasDown && (!hasUp || abs(position.z - down.z) < abs(up.z - position.z))
        ? position - down : up - position;
    // Nearest sampling can move the depth lookup by half a texel on either
    // axis. Account for that footprint on sloping surfaces, especially at low resolution.
    pixelDepthTolerance = 0.5 * (abs(dx.z) + abs(dy.z));
    // Test angular degeneracy independently of pixel size and camera distance.
    float dxLengthSquared = dot(dx, dx);
    float dyLengthSquared = dot(dy, dy);
    if (min(dxLengthSquared, dyLengthSquared) < 1e-20)
        return facingCamera;
    vec3 normal = cross(dx * inversesqrt(dxLengthSquared), dy * inversesqrt(dyLengthSquared));
    if (dot(normal, normal) < 1e-12)
        return facingCamera;
    normal = normalize(normal);
    return dot(normal, facingCamera) < 0.0 ? -normal : normal;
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

    vec3 normal = vec3(0.0);
    float pixelDepthTolerance = 0.0;
    if (gFixSelfOcclusion)
        normal = SurfaceNormal(pos, pixelDepthTolerance);
    float bias = gFixSelfOcclusion ? 0.025 + pixelDepthTolerance : 0.0;
    float occlusion = 0.0;
    int validSamples = 0;
    for (int i = 0; i < MAX_KERNEL_SIZE; ++i)
    {
        // OGLDev's kernel already contains the spatial offsets. gSampleRad is
        // only the depth-range rejection threshold, not a kernel scale.
        vec3 sampleOffset = gKernel[i];
        // Reflect offsets below the local surface into its visible hemisphere.
        // This removes the plane's own interior from the occlusion test.
        if (gFixSelfOcclusion)
            sampleOffset -= 2.0 * min(dot(sampleOffset, normal), 0.0) * normal;
        vec3 samplePos = pos + sampleOffset;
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
            occlusion += step(samplePos.z + bias, sampleDepth);
    }
    // Off-screen samples contain no visibility information. Exclude them from
    // both the sum and divisor instead of treating them as fully visible.
    float visibility = validSamples > 0 ? 1.0 - occlusion / float(validSamples) : 1.0;
    // The correction uses linear visibility; the toggle retains the reference's square.
    FragColor = gFixSelfOcclusion ? visibility : visibility * visibility;
}
