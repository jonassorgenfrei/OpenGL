#version 430 core

in vec2 texture_coords;
layout (location = 0) out vec4 frag;

uniform sampler2D opaqueTex;
uniform sampler2D frontTex;
uniform sampler2D backTex;

void main()
{
	vec3 opaque = texture(opaqueTex, texture_coords).rgb;
	vec4 front = texture(frontTex, texture_coords);
	vec4 back = texture(backTex, texture_coords);

	// Both accumulators store premultiplied color and opacity.
	// The fraction of light still transmitted by each stack is 1 - alpha.
	vec3 behind = back.rgb + (1.0 - back.a) * opaque;
	frag = vec4(front.rgb + (1.0 - front.a) * behind, 1.0);
}
