#version 330 core
out vec4 FragColor;
in vec2 TexCoords;

uniform sampler2D environmentMap;
uniform vec3 coefficients[9];
uniform int level;

const float PI = 3.14159265359;

vec3 reconstruct(vec2 uv)
{
    // Undo the equirectangular projection. Longitude wraps around the panorama,
    // while the polar angle goes from zero at the top to pi at the bottom.
    float phi = (2.0 * uv.x - 1.0) * PI;
    float theta = (1.0 - uv.y) * PI;
    float x = sin(theta) * cos(phi);
    float y = sin(theta) * sin(phi);
    float z = cos(theta);

    // l = 0: Y_00 = 1 / sqrt(4 pi). Multiplying by this constant a second
    // time after projection gives the average radiance over the entire sphere.
    vec3 color = coefficients[0] * 0.282095;

    // l = 1: the three linear terms distinguish opposite directions.
    if (level >= 2)
    {
        color += coefficients[1] * (0.488603 * y);
        color += coefficients[2] * (0.488603 * z);
        color += coefficients[3] * (0.488603 * x);
    }

    // l = 2: quadratic terms can brighten two opposite sides at once.
    if (level >= 3)
    {
        color += coefficients[4] * (1.092548 * x * y);
        color += coefficients[5] * (1.092548 * y * z);
        color += coefficients[6] * (0.315392 * (3.0 * z * z - 1.0));
        color += coefficients[7] * (1.092548 * x * z);
        color += coefficients[8] * (0.546274 * (x * x - y * y));
    }
    return color;
}

void main()
{
    vec3 color = level == 0 ? texture(environmentMap, TexCoords).rgb : reconstruct(TexCoords);

    // A truncated sum can undershoot zero near bright features. Keep the signed
    // terms until the sum is complete, then tone map both views identically.
    color = max(color, vec3(0.0));
    color = color / (color + vec3(1.0));
    color = pow(color, vec3(1.0 / 2.2));
    FragColor = vec4(color, 1.0);
}
