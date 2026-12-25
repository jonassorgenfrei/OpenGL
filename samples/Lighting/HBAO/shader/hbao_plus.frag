#version 330 core
out float FragColor;

uniform sampler2D gFaceNormal;
uniform mat4 projection;
uniform float radius;
uniform float bias;
uniform bool distanceWeight;

const int directions = 8;
const float twoPi = 6.2831853;

// Window depth is nonlinear. Undo the perspective divide before measuring
// distances. In OpenGL the camera looks along -Z and NDC depth is in [-1,1].
vec3 viewPosition(ivec2 pixel, float depth, ivec2 size)
{
    vec2 ndc = 2.0 * (vec2(pixel) + 0.5) / vec2(size) - 1.0;
    float z = -projection[3][2] / (2.0 * depth - 1.0 + projection[2][2]);
    return vec3(-z * ndc / vec2(projection[0][0], projection[1][1]), z);
}

uniform sampler2D tiledDepth;

void main()
{
    ivec2 atlas = ivec2(gl_FragCoord.xy);
    ivec2 tileSize = textureSize(tiledDepth, 0) / 4;
    ivec2 tile = atlas / tileSize;
    ivec2 local = atlas % tileSize;
    ivec2 size = textureSize(gFaceNormal, 0);
    ivec2 pixel = local * 4 + tile;
    float depth = texelFetch(tiledDepth, atlas, 0).r;
    FragColor = 1.0;
    if (depth >= 1.0)
        return; // includes padding at the right and top edges

    vec3 P = viewPosition(pixel, depth, size);
    vec3 N = texelFetch(gFaceNormal, pixel, 0).xyz;
    // One texel within a tile spans four pixels in the original depth image.
    float radiusInTile = radius * projection[1][1] * float(size.y) / (-2.0 * P.z) / 4.0;
    float occlusion = 0.0;

    // Fixed directions let adjacent fragments read adjacent depth values.
    // Keep every lookup inside this tile, even near the edge of the screen.
    for (int i = 0; i < directions; ++i)
    {
        float angle = twoPi * float(i) / float(directions);
        vec2 direction = vec2(cos(angle), sin(angle));
        for (int j = 0; j < 4; ++j)
        {
            float stepSize = max(radiusInTile / 4.0, 1.0);
            ivec2 offset = ivec2(round(direction * (1.0 + float(j) * stepSize)));
            ivec2 p = local + offset;
            if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, tileSize)))
                break;
            float sampleDepth = texelFetch(tiledDepth, atlas + offset, 0).r;
            if (sampleDepth >= 1.0)
                continue;

            // HBAO+ approximation: accumulate each sample's elevation above
            // the face directly. No running maximum or inverse sine is needed.
            vec3 delta = viewPosition(pixel + 4 * offset, sampleDepth, size) - P;
            float d2 = dot(delta, delta);
            if (d2 >= radius * radius)
                continue;
            float elevation = dot(N, delta) * inversesqrt(d2);
            float weight = distanceWeight ? 1.0 - d2 / (radius * radius) : 1.0;
            occlusion += max(elevation - sin(bias), 0.0) * weight;
        }
    }
    // A uniformly sampled hemisphere has mean cosine 1/2.
    FragColor = clamp(1.0 - 2.0 * occlusion / (4.0 * float(directions)), 0.0, 1.0);
}
