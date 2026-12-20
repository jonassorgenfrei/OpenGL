#version 330 core
in vec2 uv;
out vec4 color;
uniform sampler2DArray shadowPages;
uniform isampler2D pageTable;
uniform int displayMode;
uniform int debugMip;
uniform int owners[64];
void main()
{
    if (displayMode == 0)
    {
        int side = 64 >> debugMip;
        ivec2 page = min(ivec2(uv * side), ivec2(side-1));
        int slot = texelFetch(pageTable, ivec2(page.x, page.y + 128 - (128 >> debugMip)), 0).r - 1;
        vec3 tint = slot < 0 ? vec3(0.06, 0.08, 0.12) :
                    0.3 + 0.7 * fract(vec3(0.37, 0.61, 0.83) * float(slot+1));
        vec2 cell = fract(uv * side);
        if (min(cell.x, cell.y) < 0.04) tint *= 0.4;
        color = vec4(tint, 1);
    }
    else
    {
        ivec2 cell = min(ivec2(uv * 8.0), ivec2(7));
        int slot = cell.y * 8 + cell.x;
        float depth = texture(shadowPages, vec3(fract(uv * 8.0), float(slot))).r;
        float value = owners[slot] < 0 || depth >= 1.0 ? 0.08 : 1.0 - depth;
        vec2 local = fract(uv * 8.0);
        color = vec4(vec3(min(local.x, local.y) < 0.025 ? 0.02 : value), 1);
    }
}
