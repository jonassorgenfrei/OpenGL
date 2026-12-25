#version 330 core
out float FragColor;
uniform sampler2D hbaoInput;
uniform sampler2D gPosition;

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 size = textureSize(gPosition, 0);
    float depth = -texelFetch(gPosition, pixel, 0).z;
    float sum = 0.0;
    float weightSum = 0.0;

    // Smooth the jitter pattern without spreading dark contact shadows from
    // the nanosuit onto the wall behind it. The center always has weight 1.
    for (int y = -2; y <= 2; ++y)
    for (int x = -2; x <= 2; ++x)
    {
        ivec2 p = clamp(pixel + ivec2(x, y), ivec2(0), size - 1);
        float dz = (depth + texelFetch(gPosition, p, 0).z) / max(0.01 * depth, 0.001);
        float weight = exp(-0.2 * float(x*x + y*y) - dz*dz);
        sum += weight * texture(hbaoInput, (vec2(p) + 0.5) / vec2(size)).r;
        weightSum += weight;
    }
    FragColor = sum / weightSum;
}
