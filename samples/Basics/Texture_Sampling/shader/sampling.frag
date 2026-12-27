#version 430 core
in vec2 texCoord;
out vec4 fragColor;
uniform sampler2D wall;
uniform int method;
uniform float aspect;
uniform float lod;
uniform float gradientScale;

void main()
{
    // Crop the square image to the panel without stretching the bricks.
    vec2 uv = (texCoord - 0.5) * min(vec2(aspect, 1.0 / aspect), vec2(1.0)) + 0.5;

    if (method == 0)
    {
        // The hardware estimates the footprint from neighboring fragments.
        fragColor = texture(wall, uv);
    }
    else if (method == 1)
    {
        // A fractional LOD blends adjacent levels with trilinear filtering.
        fragColor = textureLod(wall, uv, lod);
    }
    else if (method == 2)
    {
        // Doubling both derivatives covers twice the width and height in
        // texture space, selecting one coarser mip without moving the UVs.
        fragColor = textureGrad(wall, uv, dFdx(uv) * gradientScale, dFdy(uv) * gradientScale);
    }
    else
    {
        // Fetch one texel from the lower integer level. Neither filtering
        // nor wrapping applies. textureSize reports the view-relative size.
        int level = int(lod);
        ivec2 size = textureSize(wall, level);
        ivec2 texel = clamp(ivec2(uv * size), ivec2(0), size - 1);
        fragColor = texelFetch(wall, texel, level);
    }
}
