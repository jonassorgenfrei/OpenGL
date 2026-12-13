#version 330 core
out vec4 FragColor;
in vec2 TexCoords;
uniform sampler2D brdfLUT;

void main()
{
    FragColor = vec4(texture(brdfLUT, TexCoords).rg, 0.0, 1.0);
}
