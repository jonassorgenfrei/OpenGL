#version 330 core
layout (location = 0) out vec4 positionOut;
layout (location = 1) out vec4 normalOut;
layout (location = 2) out vec4 fluxOut;
in vec3 worldPosition;
in vec3 worldNormal;
uniform vec3 baseColor;
uniform vec3 lightDirection; // From the surface toward the directional light.
uniform vec3 lightIrradiance;
uniform float projectedTexelArea;

void main()
{
    vec3 n = normalize(worldNormal);
    positionOut = vec4(worldPosition, 1.0); // Alpha zero in cleared/empty texels.
    normalOut = vec4(n, 1.0);
    // For an orthographic directional light, A_surface * cos(theta) equals
    // A_projected. Multiplying by cos(theta) again would count it twice.
    // Store reflected POWER per texel, not outgoing radiance or display RGB.
    fluxOut = vec4(dot(n, lightDirection) > 0.0
        ? baseColor * lightIrradiance * projectedTexelArea : vec3(0.0), 1.0);
}
