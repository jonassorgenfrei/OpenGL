#version 330 core
out vec4 fragmentColor;
in vec2 uv;
uniform sampler2D rsmDepth;
uniform sampler2D rsmPosition;
uniform sampler2D rsmNormal;
uniform sampler2D rsmFlux;
uniform int attachment;
uniform float projectedTexelArea;

void main()
{
    vec3 color = vec3(0.025, 0.03, 0.045);
    if (texture(rsmPosition, uv).a > 0.0)
    {
        if (attachment == 0) color = vec3(1.0 - texture(rsmDepth, uv).r);
        if (attachment == 1) color = clamp((texture(rsmPosition, uv).xyz + vec3(5, 0, 5)) / vec3(10, 5, 10), 0.0, 1.0);
        if (attachment == 2) color = texture(rsmNormal, uv).xyz * 0.5 + 0.5;
        // Divide out texel area for a readable resolution-independent preview.
        if (attachment == 3)
        {
            vec3 reflected = texture(rsmFlux, uv).rgb / projectedTexelArea;
            color = pow(reflected / (vec3(1.0) + reflected), vec3(1.0 / 2.2));
        }
    }
    fragmentColor = vec4(color, 1.0);
}
