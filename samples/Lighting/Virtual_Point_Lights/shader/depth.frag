#version 410 core
in vec3 worldPos;
uniform vec3 lightPos;
uniform float farPlane;

void main()
{
    // Store radial distance so the same comparison works on all six faces.
    gl_FragDepth = length(worldPos - lightPos) / farPlane;
}
