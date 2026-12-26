#version 330 core
out vec4 FragColor;

in vec3 Normal;

uniform vec3 lightDir;
uniform sampler1D colorSet;
uniform bool outline;

void main()
{
	if (outline)
	{
		FragColor = vec4(0.0, 0.0, 0.0, 1.0);
		return;
	}

	// Both vectors are in world space. Normalize again after interpolation.
	// A surface facing away from the light gets the first color (intensity 0).
	float intensity = max(dot(normalize(Normal), normalize(lightDir)), 0.0);

	// With four texels and nearest filtering, [0, 0.25) selects the first
	// color, [0.25, 0.5) the second, and so on. Each band is flat.
	FragColor = texture(colorSet, intensity);
}
