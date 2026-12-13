#version 330 core
out vec4 fragmentColor;
uniform sampler2D indirectLight;
uniform sampler2D surfacePosition;
uniform sampler2D surfaceNormal;
uniform ivec2 direction;

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 size = textureSize(indirectLight, 0);
    vec4 center = texelFetch(surfacePosition, pixel, 0);
    vec3 n = texelFetch(surfaceNormal, pixel, 0).xyz;
    float footprint = max(length(dFdx(center.xyz)), length(dFdy(center.xyz)));
    if (center.a == 0.0) { fragmentColor = vec4(0.0); return; }

    vec3 sum = vec3(0.0);
    float totalWeight = 0.0;
    float worldSigma = max(6.0 * footprint, 0.05);
    for (int i = -5; i <= 5; ++i)
    {
        ivec2 neighbor = pixel + direction * i;
        if (any(lessThan(neighbor, ivec2(0))) || any(greaterThanEqual(neighbor, size))) continue;
        vec4 p = texelFetch(surfacePosition, neighbor, 0);
        vec3 neighborNormal = texelFetch(surfaceNormal, neighbor, 0).xyz;
        if (p.a == 0.0 || dot(n, neighborNormal) < 0.95) continue;
        vec3 delta = p.xyz - center.xyz;
        // Reject other surface planes and disconnected geometry, even if their
        // screen pixels are adjacent. Direct light and silhouettes stay sharp.
        float weight = exp(-float(i*i) / 18.0)
                     * exp(-abs(dot(n, delta)) / 0.02)
                     * exp(-dot(delta, delta) / (worldSigma * worldSigma));
        sum += texelFetch(indirectLight, neighbor, 0).rgb * weight;
        totalWeight += weight;
    }
    fragmentColor = vec4(sum / max(totalWeight, 0.00001), 1.0);
}
