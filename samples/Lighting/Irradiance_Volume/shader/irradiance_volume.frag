#version 330 core
out vec4 FragColor;

in vec3 WorldPos;
in vec3 Normal;

uniform sampler3D coefficients[9];
uniform vec3 extent;
uniform vec3 center;
uniform vec3 radiance;
uniform bool isPanel;
uniform bool isProbe;
uniform bool interpolate;
uniform int bands;

const float PI = 3.14159265;

vec3 irradiance(vec3 position, vec3 n)
{
    // Locate the surface point between grid nodes. The first and last probes
    // are at texel centers, half a texel inside the texture boundaries.
    vec3 size = vec3(textureSize(coefficients[0], 0));
    vec3 grid = (position + extent) / (2.0 * extent) * (size - 1.0);
    if (!interpolate)
        grid = floor(grid + 0.5);
    vec3 uvw = (grid + 0.5) / size;

    // GL_LINEAR blends the eight neighboring coefficients in each 3D texture.
    // The SH sum is linear, so this gives the same result as evaluating all
    // eight probes at the same world-space normal and blending the results.
    vec3 E = texture(coefficients[0], uvw).rgb * 0.282095;
    if (bands >= 2)
    {
        E += texture(coefficients[1], uvw).rgb * (0.488603 * n.y);
        E += texture(coefficients[2], uvw).rgb * (0.488603 * n.z);
        E += texture(coefficients[3], uvw).rgb * (0.488603 * n.x);
    }
    if (bands >= 3)
    {
        E += texture(coefficients[4], uvw).rgb * (1.092548 * n.x * n.y);
        E += texture(coefficients[5], uvw).rgb * (1.092548 * n.y * n.z);
        E += texture(coefficients[6], uvw).rgb * (0.315392 * (3.0 * n.z * n.z - 1.0));
        E += texture(coefficients[7], uvw).rgb * (1.092548 * n.x * n.z);
        E += texture(coefficients[8], uvw).rgb * (0.546274 * (n.x * n.x - n.y * n.y));
    }

    // Truncating the series can produce small negative lobes.
    return max(E, vec3(0.0));
}

void main()
{
    vec3 color = radiance;
    if (!isPanel)
    {
        // A white Lambertian receiver converts irradiance to outgoing radiance.
        vec3 position = isProbe ? center : WorldPos;
        color = irradiance(position, normalize(Normal)) / PI;
    }

    color = color / (color + vec3(1.0));
    FragColor = vec4(pow(color, vec3(1.0 / 2.2)), 1.0);
}
