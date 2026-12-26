#version 330 core
out vec4 FragColor;

in VS_OUT {
	vec2 TexCoords;
	vec3 TangentRay;
} fs_in;

uniform sampler2D wallMap;
uniform sampler2D woodMap;
uniform sampler2D pictureMap;
uniform bool interiorMapping;
uniform float roomDepth;

/*
 * The window is the entry point of the ray p(t) = origin + t * ray.
 * The room extends from (0, 0, -roomDepth) to (1, 1, 0).
 * For each axis only the plane in the direction of travel can be hit.
 */
vec3 IntersectRoom(vec2 window, vec3 ray, out vec3 normal)
{
	vec3 origin = vec3(window, 0.0);
	vec3 plane = vec3(step(vec2(0.0), ray.xy), -roomDepth);

	// Solve p(t) = plane separately for x, y and z. A parallel ray
	// never reaches that pair of walls, so give it a large distance.
	vec3 t = vec3(1e20);
	if (ray.x != 0.0)
		t.x = (plane.x - origin.x) / ray.x;
	if (ray.y != 0.0)
		t.y = (plane.y - origin.y) / ray.y;
	t.z = plane.z / ray.z;

	// Starting inside the box, the first exit is the smallest positive t.
	float first = min(min(t.x, t.y), t.z);
	if (first == t.x)
		normal = vec3(-sign(ray.x), 0.0, 0.0);
	else if (first == t.y)
		normal = vec3(0.0, -sign(ray.y), 0.0);
	else
		normal = vec3(0.0, 0.0, 1.0);

	return origin + first * ray;
}

vec3 InteriorColor(vec3 hit, vec3 normal, vec2 cell)
{
	// Drop the coordinate that is constant on the selected plane.
	vec2 uv = hit.xy;
	if (normal.x != 0.0)
		uv = vec2(-hit.z / roomDepth, hit.y);
	else if (normal.y != 0.0)
		uv = vec2(hit.x, -hit.z / roomDepth);

	// A window keeps its color and decoration as the camera moves.
	float room = mod(3.0 * cell.x + 2.0 * cell.y, 7.0);
	vec3 tint = room < 3.0 ? vec3(1.0, 0.76, 0.48) : vec3(0.54, 0.81, 1.0);
	// Sample before branching so neighboring fragments can provide
	// texture coordinate derivatives for mipmap selection.
	vec3 plaster = texture(wallMap, uv).rgb;
	vec3 wood = texture(woodMap, normal.y > 0.0 ? uv : uv.yx).rgb;
	vec2 center = vec2(0.40 + 0.035 * room, 0.58);
	vec2 picture = (uv - center) / vec2(0.48, 0.32);
	vec3 landscape = texture(pictureMap, vec2(0.5 + picture.x, 0.5 - picture.y)).rgb;

	vec3 color = tint * (0.55 + 0.65 * plaster);
	if (normal.y > 0.0)
		color = wood;
	else if (normal.y < 0.0)
		color *= 0.85;
	else
	{
		// Wood paneling and a framed landscape make the displacement
		// of the back wall easy to follow when rotating the facade.
		if (uv.y < 0.24)
			color = wood * 0.8;
		if (normal.z > 0.0)
		{
			float edge = max(abs(picture.x), abs(picture.y));
			if (edge < 0.56)
				color = vec3(0.16, 0.10, 0.07);
			if (edge < 0.5)
				color = landscape;
		}
		else
			color *= 0.66;
	}

	// Approximate the darker corners where two surfaces meet.
	vec2 margin = min(uv, 1.0 - uv);
	color *= 0.65 + 0.35 * smoothstep(0.0, 0.17, min(margin.x, margin.y));

	return color * (room == 1.0 || room == 5.0 ? 0.48 : 1.0);
}

void main()
{
	vec2 cell = floor(fs_in.TexCoords);
	vec2 window = fract(fs_in.TexCoords);

	// Flat reference: paste the back wall directly onto the window.
	vec3 normal = vec3(0.0, 0.0, 1.0);
	vec3 hit = vec3(window, -roomDepth);
	if (interiorMapping)
		hit = IntersectRoom(window, fs_in.TangentRay, normal);

	vec3 interior = InteriorColor(hit, normal, cell);

	// Keep the facade and window frames on the actual triangle surface.
	vec2 border = min(window, 1.0 - window);
	float edge = min(border.x, border.y);
	vec3 color = 0.58 * texture(wallMap, fs_in.TexCoords).rgb;
	if (edge > 0.07)
		color = vec3(0.09, 0.12, 0.15);
	if (edge > 0.095 && abs(window.y - 0.78) > 0.009)
		color = interior;

	FragColor = vec4(color, 1.0);
}
