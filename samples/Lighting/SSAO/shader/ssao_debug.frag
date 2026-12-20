#version 330 core
in vec2 TexCoords;
out vec4 FragColor;
uniform sampler2D ssaoInput;

void main()
{
    float visibility = texture(ssaoInput, TexCoords).r;
    FragColor = vec4(vec3(visibility), 1.0);
}
