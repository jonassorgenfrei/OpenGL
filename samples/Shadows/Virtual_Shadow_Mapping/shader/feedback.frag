#version 330 core
in vec3 lightPosition;
layout(location = 0) out vec4 feedback;
uniform vec2 derivativeScale;
uniform float lodBias;
uniform int mode;
uniform int coarsestMip;
void main()
{
    // Feedback renders at reduced resolution. Convert its derivatives back to
    // the scene's pixel footprint before choosing a virtual shadow mip.
    float footprint = max(length(dFdx(lightPosition.xy)) * derivativeScale.x,
                          length(dFdy(lightPosition.xy)) * derivativeScale.y) * 8192.0;
    // log2 converts texels per camera pixel to a mip: a footprint of 4 chooses
    // mip 2 before bias. Increasing the bias requests coarser, cheaper detail.
    float mip = clamp(floor(log2(max(footprint, 1.0)) + lodBias), 0.0, float(coarsestMip));
    if (mode == 1) mip = 0.0;
    if (mode == 2) mip = float(coarsestMip);
    bool inside = all(greaterThanEqual(lightPosition, vec3(0.0))) &&
                  all(lessThan(lightPosition, vec3(1.0)));
    // The CPU interprets RG as virtual UV, B as mip, and A as validity. The
    // cleared background has A = 0 and therefore cannot request shadow pages.
    feedback = vec4(lightPosition.xy, mip, inside ? 1.0 : 0.0);
}
