#version 330 core
out vec4 FragColor;
in vec2 TexCoords;

uniform sampler2D environmentMap;
const float PI = 3.14159265359;

vec3 direction(vec2 uv)
{
    float phi = (uv.x - 0.5) * 2.0 * PI;
    float theta = (1.0 - uv.y) * PI;
    return vec3(sin(theta) * cos(phi), sin(theta) * sin(phi), cos(theta));
}

void main()
{
    // Level 0 reference: integrate the HDRI directly for each surface normal.
    // A lower mip averages small bright sources within each integration cell.
    vec3 N = direction(TexCoords);
    ivec2 size = textureSize(environmentMap, 4);
    vec3 sum = vec3(0.0);
    for (int y = 0; y < size.y; ++y)
    {
        for (int x = 0; x < size.x; ++x)
        {
            vec2 uv = (vec2(x, y) + 0.5) / vec2(size);
            vec3 L = direction(uv);
            float cosTheta = max(dot(N, L), 0.0);
            sum += texelFetch(environmentMap, ivec2(x, y), 4).rgb * cosTheta * sin(uv.y * PI);
        }
    }
    // Multiply by dPhi * dTheta and divide by pi for a white Lambertian surface.
    FragColor = vec4(sum * (2.0 * PI / float(size.x * size.y)), 1.0);
}
