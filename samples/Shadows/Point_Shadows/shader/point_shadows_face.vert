#version 330 core
layout (location = 0) in vec3 aPos;

out vec4 FragPos;

uniform mat4 model;
uniform mat4 shadowMatrix;

void main()
{
	// Both paths pass world space positions to the same radial depth calculation.
	FragPos = model * vec4(aPos, 1.0);
	gl_Position = shadowMatrix * FragPos;
}
