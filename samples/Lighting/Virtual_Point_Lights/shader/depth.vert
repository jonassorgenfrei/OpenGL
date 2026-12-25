#version 410 core
layout (location = 0) in vec3 aPos;

uniform mat4 model;
uniform mat4 lightSpace;
out vec3 worldPos;

void main()
{
    worldPos = vec3(model * vec4(aPos, 1.0));
    gl_Position = lightSpace * vec4(worldPos, 1.0);
}
