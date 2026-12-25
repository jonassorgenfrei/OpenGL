#version 330 core
out vec4 FragColor;
in vec2 TexCoords;

uniform sampler2D environmentMap;
uniform sampler2D diffuseMap;
uniform vec3 coefficients[81];
uniform int level;
uniform float rotation;
uniform bool showSphere;
uniform bool mirror;
uniform bool smoothBands;

const float PI = 3.14159265359;

// A diffuse surface integrates incoming radiance against max(dot(N,L),0) / pi.
// In SH this convolution reduces to scaling each degree l by a single number:
// 2 * integral from 0 to 1 of t * P_l(t) dt. High frequencies nearly disappear.
const float diffuseWeight[9] = float[](
    1.0, 2.0/3.0, 1.0/4.0, 0.0, -1.0/24.0, 0.0, 1.0/64.0, 0.0, -1.0/128.0
);

vec3 reconstruct(float phi, float z, bool diffuse)
{
    // Use the same normalized Legendre recurrence as the projection in main.cpp.
    // Here we multiply by the stored RGB coefficients to synthesize one direction.
    float radius = sqrt(max(1.0 - z * z, 0.0));
    float diagonal = 1.0 / sqrt(4.0 * PI);
    vec3 color = vec3(0.0);
    for (int m = 0; m < level; ++m)
    {
        float order = float(m);
        if (m > 0)
            diagonal *= radius * sqrt((2.0 * order + 1.0) / (2.0 * order));

        float c = m == 0 ? 1.0 : sqrt(2.0) * cos(order * phi);
        float s = sqrt(2.0) * sin(order * phi);
        float previous = 0.0, current = diagonal;
        for (int l = m; l < level; ++l)
        {
            int center = l * (l + 1);
            vec3 pair = coefficients[center + m] * c + coefficients[center - m] * s;
            // Abruptly cutting off the sum causes rings near bright windows.
            // A Gaussian window attenuates high degrees while preserving the mean.
            float degree = float(l);
            float window = smoothBands ? exp(-3.5 * degree * (degree + 1.0) / float(level * level)) : 1.0;
            color += pair * current * window * (diffuse ? diffuseWeight[l] : 1.0);

            float nextDegree = degree + 1.0;
            float a = sqrt((4.0 * nextDegree * nextDegree - 1.0) / (nextDegree * nextDegree - order * order));
            float b = l == m ? 0.0 : sqrt((degree * degree - order * order) / (4.0 * degree * degree - 1.0));
            float next = a * (z * current - b * previous);
            previous = current;
            current = next;
        }
    }
    // Truncation can cause ringing. Clamp only after summing all signed terms.
    return max(color, vec3(0.0));
}

vec3 lighting(vec3 direction, bool diffuse)
{
    // Rotate the lookup direction back into the original environment.
    float phi = atan(direction.y, direction.x) - rotation;
    if (level > 0)
        return reconstruct(phi, direction.z, diffuse);

    vec2 uv = vec2(0.5 + phi / (2.0 * PI), 0.5 + asin(clamp(direction.z, -1.0, 1.0)) / PI);
    return diffuse ? textureLod(diffuseMap, uv, 0.0).rgb : textureLod(environmentMap, uv, 0.0).rgb;
}

void main()
{
    // Orthographic sphere: +X points into the panorama, +Y right and +Z up.
    vec2 p = (TexCoords - 0.5) * vec2(2.0, 1.0) / 0.23;
    float r2 = dot(p, p);
    vec3 color;
    if (showSphere && r2 < 1.0)
    {
        vec3 N = vec3(-sqrt(1.0 - r2), p);
        vec3 V = vec3(-1.0, 0.0, 0.0);
        vec3 R = reflect(-V, N);

        if (mirror)
        {
            // A perfect mirror samples a single direction. Any blur still
            // visible here comes from the environment representation itself.
            color = lighting(R, false);
        }
        else
        {
            // Approximate a very rough coating with a broad cosine lobe around R.
            // Reuse the diffuse convolution, but center it on R instead of N.
            // This keeps the material comparison independent of SH smoothing.
            vec3 diffuse = 0.35 * lighting(N, true);
            vec3 reflection = lighting(R, true);
            float fresnel = 0.04 + 0.96 * pow(1.0 - dot(N, V), 5.0);
            color = mix(diffuse, reflection, fresnel);
        }
    }
    else
    {
        vec2 uv = TexCoords - vec2(rotation / (2.0 * PI), 0.0);
        if (level == 0)
            color = textureLod(environmentMap, uv, 0.0).rgb;
        else
            color = reconstruct((uv.x - 0.5) * 2.0 * PI, sin((uv.y - 0.5) * PI), false);
    }

    // Apply the same tone mapping and gamma correction to every view.
    color = color / (color + vec3(1.0));
    FragColor = vec4(pow(color, vec3(1.0 / 2.2)), 1.0);
}
