#version 330 core
in vec3 lightPosition;
layout(location = 0) out vec4 feedback;
uniform vec2 derivativeScale;
uniform float lodBias;
uniform int mode;
void main()
{
    // Feedback renders at reduced resolution. Convert its derivatives back to
    // the scene's pixel footprint before choosing a virtual shadow mip.
    float footprint = max(length(dFdx(lightPosition.xy)) * derivativeScale.x,
                          length(dFdy(lightPosition.xy)) * derivativeScale.y) * 8192.0;
    float mip = clamp(floor(log2(max(footprint, 1.0)) + lodBias), 0.0, 6.0);
    if (mode == 1) mip = 0.0;
    if (mode == 2) mip = 6.0;
    bool inside = all(greaterThanEqual(lightPosition, vec3(0.0))) &&
                  all(lessThan(lightPosition, vec3(1.0)));
    feedback = vec4(lightPosition.xy, mip, inside ? 1.0 : 0.0);
}
