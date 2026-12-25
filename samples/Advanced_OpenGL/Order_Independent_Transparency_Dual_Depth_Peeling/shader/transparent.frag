#version 430 core

// Each output has its own blend equation. Only the depth interval is ping-ponged.
layout (location = 0) out vec2 nextRange;
layout (location = 1) out vec4 front;
layout (location = 2) out vec4 back;

uniform sampler2D previousRange;
uniform int pass;
uniform vec4 color;

void main()
{
	float depth = gl_FragCoord.z;
	front = vec4(0.0);
	back = vec4(0.0);

	// GL_MAX works component by component. Negating the first depth gives
	// max(-z) = -min(z), so a single draw finds both ends of the interval.
	nextRange = vec2(-depth, depth);
	if (pass == 0)
		return;

	vec2 range = texelFetch(previousRange, ivec2(gl_FragCoord.xy), 0).rg;
	float nearest = -range.x;
	float farthest = range.y;

	// Previously peeled layers are outside the interval. An empty interval
	// (nearest = 1, farthest = -1) rejects all fragments at this pixel.
	if (depth < nearest || depth > farthest)
		discard;

	// Only interior fragments contribute to the next interval.
	if (depth > nearest && depth < farthest)
		return;

	nextRange = vec2(-1.0);
	vec4 layer = vec4(color.rgb * color.a, color.a);

	// With an odd number of layers the last fragment is both endpoints.
	// Add it just once. RG32F preserves the depth from the same rasterization.
	if (depth == nearest)
		front = layer;
	else
		back = layer;
}
