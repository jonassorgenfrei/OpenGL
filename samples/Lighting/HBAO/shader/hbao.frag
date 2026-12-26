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

in vec2 TexCoords;
uniform sampler2D gDepth;
uniform bool useJitter;
uniform float jitter[16];

void main()
{
    // At half resolution each fragment still searches the full depth buffer.
    ivec2 size = textureSize(gDepth, 0);
    ivec2 pixel = ivec2(TexCoords * vec2(size));
    float depth = texelFetch(gDepth, pixel, 0).r;
    FragColor = 1.0;
    if (depth >= 1.0)
        return;

    vec3 P = viewPosition(pixel, depth, size);
    vec3 N = texelFetch(gFaceNormal, pixel, 0).xyz;
    vec3 V = normalize(-P);
    float radiusPixels = radius * projection[1][1] * float(size.y) / (-2.0 * P.z);
    ivec2 phase = ivec2(gl_FragCoord.xy) % 4;
    float rotation = useJitter ? jitter[phase.y * 4 + phase.x] : 0.0;
    float occlusion = 0.0;

    for (int i = 0; i < directions; ++i)
    {
        float angle = twoPi * (float(i) + rotation) / float(directions);
        vec2 direction = vec2(cos(angle), sin(angle));

        // Slice the triangle plane along this screen direction. T lies on the
        // face because dot(N,T) = 0. Measure elevation towards the viewer V.
        vec3 D = vec3(direction, 0.0);
        vec3 T = D - V * dot(N, D) / max(dot(N, V), 0.0001);
        float tangent = asin(clamp(dot(normalize(T), V), -1.0, 1.0));
        float horizon = sin(min(tangent + bias, 0.25 * twoPi));

        for (int j = 1; j <= 8; ++j)
        {
            ivec2 p = pixel + ivec2(round(direction * float(j) * radiusPixels / 8.0));
            if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, size)))
                break;
            float sampleDepth = texelFetch(gDepth, p, 0).r;
            if (sampleDepth >= 1.0 || all(equal(p, pixel)))
                continue;

            vec3 delta = viewPosition(p, sampleDepth, size) - P;
            float distanceToSample = length(delta);
            if (distanceToSample >= radius)
                continue;

            // sin(elevation) increases monotonically from -90 to +90 degrees.
            // Only a higher blocker hides a new angular interval. Weight that
            // interval by distance to soften steps at depth discontinuities.
            float elevation = dot(delta / distanceToSample, V);
            float weight = distanceWeight ? 1.0 - distanceToSample / radius : 1.0;
            occlusion += max(elevation - horizon, 0.0) * weight;
            horizon = max(horizon, elevation);
        }
    }
    FragColor = clamp(1.0 - occlusion / float(directions), 0.0, 1.0);
}
