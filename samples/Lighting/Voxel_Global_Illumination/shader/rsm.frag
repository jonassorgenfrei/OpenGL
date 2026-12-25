#version 430 core
in vec3 worldNormal;
out vec4 reflectedLight;

uniform vec3 baseColor;
uniform vec3 lightDirection;
uniform vec3 lightColor;

void main()
{
    // Equal-area texels under orthographic projection. Store diffuse radiance
    // directly, since the cone gather needs radiance per unit projected area.
    float cosine = max(dot(normalize(worldNormal), lightDirection), 0.0);
    // A nearest sample can be half a texel away along each axis. Store
    // the maximum depth change over that footprint for both comparisons.
    float bias = 0.5 * fwidth(gl_FragCoord.z) + 0.00001;
    reflectedLight = vec4(baseColor * lightColor * cosine / 3.14159265, bias);
}
