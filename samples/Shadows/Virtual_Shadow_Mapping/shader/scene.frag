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
    // lower resolution until resident; the CPU always renders the mip-6 root.
    for (int mip = wanted; mip < 6; ++mip)
        if (slotAt(uv, mip) >= 0) return mip;
    return 6;
}
float compareDepth(vec2 uv, int wanted, float receiverDepth, float slope)
{
    if (any(lessThan(uv, vec2(0))) || any(greaterThanEqual(uv, vec2(1)))) return 1.0;
    int mip = resolveMip(uv, wanted);
    int slot = slotAt(uv, mip);
    // The integer part selects the virtual page; its fractional part is the
    // coordinate within that page's 128 x 128 physical depth layer.
    vec2 localUV = fract(uv * float(64 >> mip));
    float stored = texture(shadowPages, vec3(localUV, float(slot))).r;
    // Larger fallback texels need a larger bias. All pages share the same light
    // depth interval, so the receiver depth is identical at every mip.
    float bias = (0.65 + slope * 2.0) * exp2(float(mip)) / 8192.0;
    return receiverDepth - bias <= stored ? 1.0 : 0.0;
}
void main()
{
    // Match feedback's mip rule using full-resolution derivatives here. One
    // mip step doubles a stored texel's footprint in virtual shadow space.
    float footprint = max(length(dFdx(lightPosition.xy)), length(dFdy(lightPosition.xy))) * 8192.0;
    int wanted = int(clamp(floor(log2(max(footprint, 1.0)) + lodBias), 0.0, 6.0));
    if (mode == 1) wanted = 0;
    if (mode == 2) wanted = 6;
    vec3 n = normalize(worldNormal);
    float diffuse = max(dot(n, lightDirection), 0.0);
    float visibility = 1.0;
    bool inside = all(greaterThanEqual(lightPosition, vec3(0))) && all(lessThan(lightPosition, vec3(1)));
    int resolved = 6;
    if (inside)
    {
        resolved = resolveMip(lightPosition.xy, wanted);
        float stepSize = exp2(float(resolved)) / 8192.0;
        visibility = 0.0;
        // Resolve EACH tap in virtual space; physical neighbors are unrelated.
        // This avoids sampling the wrong layer at virtual page boundaries.
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
                visibility += compareDepth(lightPosition.xy + vec2(x,y) * stepSize,
                                           resolved, lightPosition.z, 1.0 - diffuse);
        visibility /= 9.0;
    }
    float checker = mod(floor(worldPosition.x) + floor(worldPosition.z), 2.0);
    vec3 albedo = baseColor * mix(0.8, 1.0, checker);
    // visibility is the fraction of PCF comparisons that passed (1 = lit).
    // Shadows attenuate direct diffuse light; ambient light remains visible.
    vec3 lit = albedo * (0.22 + 0.78 * diffuse * visibility);
    if (residency && inside)
    {
        vec3 mipColor = mix(vec3(0.1, 0.8, 0.4), vec3(0.8, 0.2, 0.9), float(resolved) / 6.0);
        if (resolved > wanted) mipColor = vec3(1.0, 0.45, 0.08);
        vec2 cell = fract(lightPosition.xy * float(64 >> resolved));
        float edge = min(min(cell.x, cell.y), min(1.0-cell.x, 1.0-cell.y));
        lit = mix(lit, mipColor, 0.55) * (edge < 0.025 ? 0.4 : 1.0);
    }
    color = vec4(pow(lit, vec3(1.0 / 2.2)), 1.0);
}
