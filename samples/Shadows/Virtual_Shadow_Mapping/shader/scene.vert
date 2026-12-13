#version 330 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
uniform mat4 model;
uniform mat4 viewProjection;
uniform mat4 lightMatrix;
out vec3 worldPosition;
out vec3 worldNormal;
out vec3 lightPosition;
void main()
{
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = mat3(transpose(inverse(model))) * normal;
    // This directional light uses an orthographic projection (clip w = 1).
    // Map its [-1,1] clip coordinates to [0,1] for virtual UV and depth lookup.
    lightPosition = (lightMatrix * world).xyz * 0.5 + 0.5;
    gl_Position = viewProjection * world;
}
