#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoords;

out VS_OUT {
	vec2 TexCoords;
	vec3 TangentRay;
} vs_out;

uniform mat4 projection;
uniform mat4 view;
uniform mat4 model;
uniform vec3 viewPos;

void main()
{
	vec4 worldPos = model * vec4(aPos, 1.0);
	vs_out.TexCoords = aTexCoords;

	/*
	 * On this quad, increasing u follows +x and increasing v follows +y.
	 * The model only rotates, so its columns are already the orthonormal
	 * tangent, bitangent and normal in world space.
	 */
	mat3 TBN = mat3(model);
	// Trace from the eye through the window. Inside the room z is negative.
	vs_out.TangentRay = transpose(TBN) * (worldPos.xyz - viewPos);

	gl_Position = projection * view * worldPos;
}
