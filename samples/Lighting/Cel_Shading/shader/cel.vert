#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;

out vec3 Normal;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
uniform bool outline;

void main()
{
	vec3 position = aPos;
	// In the second pass, move each vertex along its own outward normal.
	// The distance is in model units, so the line gets thinner with distance.
	if (outline)
		position += 0.035 * normalize(aNormal);

	Normal = mat3(transpose(inverse(model))) * aNormal;
	gl_Position = projection * view * model * vec4(position, 1.0);
}
