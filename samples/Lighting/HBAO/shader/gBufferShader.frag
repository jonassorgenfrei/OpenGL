#version 330 core
layout (location = 0) out vec3 gPosition;
layout (location = 1) out vec3 gNormal;
layout (location = 2) out vec3 gFaceNormal;

in vec3 FragPos;
in vec3 Normal;

void main()
{
    gPosition = FragPos;
    gNormal = normalize(Normal);

    // Depth samples lie on the triangle plane. An interpolated shading normal
    // could tilt the tangent below that plane and shadow the face itself.
    vec3 face = normalize(cross(dFdx(FragPos), dFdy(FragPos)));
    gFaceNormal = dot(face, -FragPos) < 0.0 ? -face : face;
}
