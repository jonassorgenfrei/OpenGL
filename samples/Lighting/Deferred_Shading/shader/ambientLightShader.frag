#version 330 core
out vec4 FragColor;

uniform sampler2D gAlbedoSpec;
uniform float ambientIntensity;

void main()
{
	vec3 albedo = texelFetch(gAlbedoSpec, ivec2(gl_FragCoord.xy), 0).rgb;
	FragColor = vec4(albedo * ambientIntensity, 1.0);
}
