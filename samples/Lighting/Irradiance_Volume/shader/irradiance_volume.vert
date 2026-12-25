#version 330 core
layout (location = 0) in vec3 aPos;

out vec3 WorldPos;
out vec3 Normal;

uniform mat4 projection;
uniform mat4 view;
uniform bool isPanel;
uniform vec3 center;
uniform float radius;

void main()
{
    // Panels already have world coordinates. Spheres only translate and scale uniformly.
    WorldPos = isPanel ? aPos : center + radius * aPos;
    Normal = aPos;
    gl_Position = projection * view * vec4(WorldPos, 1.0);
}
