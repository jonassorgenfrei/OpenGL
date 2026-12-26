#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoords;

out VS_OUT {
	vec2 TexCoords;
	vec3 Ray;
} vs_out;

uniform bool background;
uniform mat4 projection;
uniform mat4 view;
uniform mat4 model;
uniform vec3 viewPos;

void main()
{
	if (background)
	{
		// Project the corners of the screen back into world directions.
		vec2 ndc = sign(aPos.xy);
		vec3 direction = (inverse(projection) * vec4(ndc, 1.0, 1.0)).xyz;
		vs_out.Ray = transpose(mat3(view)) * direction;
		gl_Position = vec4(ndc, 0.0, 1.0);
		return;
	}

	vec4 worldPos = model * vec4(aPos, 1.0);
	vs_out.TexCoords = aTexCoords;

	/*
	 * On this quad, increasing u follows +x and increasing v follows +y.
	 * The model only rotates, so its columns are already the orthonormal
	 * tangent, bitangent and normal in world space.
	 */
	mat3 TBN = mat3(model);
	// Trace from the eye through the window. Inside the room z is negative.
	vs_out.Ray = transpose(TBN) * (worldPos.xyz - viewPos);

	gl_Position = projection * view * worldPos;
}
