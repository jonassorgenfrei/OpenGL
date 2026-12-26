#version 330 core
out float Depth;
uniform sampler2D gDepth;

void main()
{
    // Tile (2,1), for example, stores pixels (2,1), (6,1), (10,1), ...
    // This is a permutation of the full image. No depth values are averaged.
    ivec2 atlas = ivec2(gl_FragCoord.xy);
    ivec2 size = textureSize(gDepth, 0);
    ivec2 tileSize = (size + 3) / 4;
    ivec2 pixel = (atlas % tileSize) * 4 + atlas / tileSize;
    Depth = any(greaterThanEqual(pixel, size)) ? 1.0 : texelFetch(gDepth, pixel, 0).r;
}
