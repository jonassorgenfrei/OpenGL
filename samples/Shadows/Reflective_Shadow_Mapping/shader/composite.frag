#version 330 core
out vec4 fragmentColor;
uniform sampler2D directLight;
uniform sampler2D indirectLight;
uniform sampler2D surfacePosition;
uniform float indirectGain;
uniform int mode;

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    if (texelFetch(surfacePosition, pixel, 0).a == 0.0)
    {
        fragmentColor = vec4(0.025, 0.03, 0.045, 1.0);
        return;
    }
    vec3 direct = texelFetch(directLight, pixel, 0).rgb;
    vec3 indirect = indirectGain * texelFetch(indirectLight, pixel, 0).rgb;
    vec3 linearColor = mode == 1 ? direct : mode == 2 ? indirect : direct + indirect;
    // Filter in linear light; tone mapping and gamma conversion happen once.
    vec3 mapped = linearColor / (vec3(1.0) + linearColor);
    fragmentColor = vec4(pow(mapped, vec3(1.0 / 2.2)), 1.0);
}
