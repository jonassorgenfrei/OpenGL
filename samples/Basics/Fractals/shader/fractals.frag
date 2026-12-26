#version 330 core

in vec2 texCoords;
out vec4 fragColor;

uniform vec2 resolution;
uniform vec2 center;
uniform float zoom;
uniform int maxIterations;
uniform bool julia;

void main()
{
    // One pixel should cover the same distance along both complex axes.
    vec2 offset = (texCoords - 0.5) * resolution;
    vec2 point = center + offset * (3.0 / (resolution.y * zoom));

    // Mandelbrot varies the parameter c and starts every orbit at zero.
    // Julia fixes c and uses the pixel as the initial value of z instead.
    vec2 c = julia ? vec2(-0.8, 0.156) : point;
    vec2 z = julia ? point : vec2(0.0);

    // Black means that we did not observe escape within the iteration limit.
    fragColor = vec4(0.01, 0.02, 0.05, 1.0);
    for (int i = 0; i < maxIterations; ++i)
    {
        // z = z^2 + c, with real and imaginary parts stored in x and y.
        z = vec2(z.x * z.x - z.y * z.y, 2.0 * z.x * z.y) + c;
        float radiusSquared = dot(z, z);
        if (radiusSquared > 4.0)
        {
            // Outside radius two the orbit escapes. The magnitude tells us
            // how far it went past the boundary, smoothing the color bands.
            float escape = float(i + 1) - log2(log2(sqrt(radiusSquared)));
            float t = 0.5 - 0.5 * cos(0.18 * escape);
            vec3 color = mix(vec3(0.02, 0.06, 0.18), vec3(0.1, 0.75, 0.95), smoothstep(0.0, 0.6, t));
            color = mix(color, vec3(1.0, 0.84, 0.5), smoothstep(0.5, 1.0, t));
            fragColor = vec4(color, 1.0);
            break;
        }
    }
}
