#version 330 core
out float FragColor;
uniform sampler2D tiledAO;

void main()
{
    // The remainder selects the tile. The quotient selects a pixel within it.
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 tileSize = textureSize(tiledAO, 0) / 4;
    FragColor = texelFetch(tiledAO, (pixel % 4) * tileSize + pixel / 4, 0).r;
}
