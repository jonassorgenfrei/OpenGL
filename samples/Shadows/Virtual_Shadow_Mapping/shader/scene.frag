#version 330 core
in vec3 worldPosition;
in vec3 worldNormal;
in vec3 lightPosition;
out vec4 color;
uniform sampler2DArray shadowPages;
uniform isampler2D pageTable;
uniform vec3 lightDirection;
uniform vec3 baseColor;
uniform int mode;
uniform bool residency;
uniform float lodBias;
uniform int coarsestMip;

int offset(int mip) { return 128 - (128 >> mip); }
int slotAt(vec2 uv, int mip)
{
    int side = 64 >> mip;
    ivec2 page = clamp(ivec2(uv * float(side)), ivec2(0), ivec2(side - 1));
    // Integer fetch preserves the exact layer ID; filtering a page table would
    // mix unrelated addresses. Decode zero (absent) back to slot -1.
    return texelFetch(pageTable, ivec2(page.x, page.y + offset(mip)), 0).r - 1;
}
int resolveMip(vec2 uv, int wanted)
{
    // The same UV identifies the containing region at every mip. Walk toward
    // lower resolution until resident; the CPU pins the whole coarsest grid.
    for (int mip = wanted; mip < coarsestMip; ++mip)
        if (slotAt(uv, mip) >= 0) return mip;
    return coarsestMip;
}
float compareDepth(vec2 uv, int wanted, vec3 receiver, vec2 depthGradient)
{
    if (any(lessThan(uv, vec2(0))) || any(greaterThanEqual(uv, vec2(1)))) return 1.0;
    int mip = resolveMip(uv, wanted);
    int slot = slotAt(uv, mip);
    float resolution = 8192.0 / exp2(float(mip));
    ivec2 virtualTexel = ivec2(floor(uv * resolution));
    // Address the exact stored texel, including when a tap falls back to a
    // coarser page. Its center can differ from both the receiver and the tap UV.
    ivec2 localTexel = virtualTexel % 128;
    float stored = texelFetch(shadowPages, ivec3(localTexel, slot), 0).r;
    vec2 sampleUV = (vec2(virtualTexel) + 0.5) / resolution;
    // Follow the receiver plane to that texel center. Comparing every PCF tap
    // against the center fragment's depth causes acne on sloped surfaces and
    // visible patches where the virtual map switches between resident mips.
    float receiverDepth = receiver.z + dot(depthGradient, sampleUV - receiver.xy);
    float bias = 0.00002; // Small numerical tolerance, not a mip-sized offset.
    return receiverDepth - bias <= stored ? 1.0 : 0.0;
}
void main()
{
    // Match feedback's mip rule using full-resolution derivatives here. One
    // mip step doubles a stored texel's footprint in virtual shadow space.
    vec3 dx = dFdx(lightPosition);
    vec3 dy = dFdy(lightPosition);
    float footprint = max(length(dx.xy), length(dy.xy)) * 8192.0;
    // Solve dz = gradient.x * du + gradient.y * dv from screen derivatives.
    // Evaluate before divergent page lookups; guard a degenerate UV projection.
    float determinant = dx.x * dy.y - dx.y * dy.x;
    vec2 depthGradient = vec2(0.0);
    if (abs(determinant) > 1e-12)
        depthGradient = vec2(dy.y * dx.z - dx.y * dy.z,
                             dx.x * dy.z - dy.x * dx.z) / determinant;
    int wanted = int(clamp(floor(log2(max(footprint, 1.0)) + lodBias), 0.0, float(coarsestMip)));
    if (mode == 1) wanted = 0;
    if (mode == 2) wanted = coarsestMip;
    vec3 n = normalize(worldNormal);
    float diffuse = max(dot(n, lightDirection), 0.0);
    float visibility = 1.0;
    bool inside = all(greaterThanEqual(lightPosition, vec3(0))) && all(lessThan(lightPosition, vec3(1)));
    int resolved = coarsestMip;
    if (inside)
    {
        resolved = resolveMip(lightPosition.xy, wanted);
        float resolution = 8192.0 / exp2(float(resolved));
        vec2 texelPosition = lightPosition.xy * resolution - 0.5;
        vec2 fraction = fract(texelPosition);
        visibility = 0.0;
        // Bilinear PCF blends depth COMPARISONS, smoothing coarse texel steps.
        // Resolve each tap in virtual space: adjacent physical layers can store
        // unrelated pages, and a neighbor may need a different fallback mip.
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 2; ++x)
            {
                vec2 tapUV = (floor(texelPosition) + vec2(x,y) + 0.5) / resolution;
                float weight = (x == 0 ? 1.0 - fraction.x : fraction.x) *
                               (y == 0 ? 1.0 - fraction.y : fraction.y);
                visibility += weight * compareDepth(tapUV, resolved, lightPosition, depthGradient);
            }
    }
    float checker = mod(floor(worldPosition.x) + floor(worldPosition.z), 2.0);
    vec3 albedo = baseColor * mix(0.8, 1.0, checker);
    // visibility is the fraction of PCF comparisons that passed (1 = lit).
    // Shadows attenuate direct diffuse light; ambient light remains visible.
    vec3 lit = albedo * (0.22 + 0.78 * diffuse * visibility);
    if (residency && inside)
    {
        vec3 mipColor = mix(vec3(0.1, 0.8, 0.4), vec3(0.8, 0.2, 0.9), float(resolved) / float(coarsestMip));
        if (resolved > wanted) mipColor = vec3(1.0, 0.45, 0.08);
        vec2 cell = fract(lightPosition.xy * float(64 >> resolved));
        float edge = min(min(cell.x, cell.y), min(1.0-cell.x, 1.0-cell.y));
        lit = mix(lit, mipColor, 0.55) * (edge < 0.025 ? 0.4 : 1.0);
    }
    color = vec4(pow(lit, vec3(1.0 / 2.2)), 1.0);
}
