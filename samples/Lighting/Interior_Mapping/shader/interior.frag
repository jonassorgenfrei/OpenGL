#version 330 core
out vec4 FragColor;

in VS_OUT {
	vec2 TexCoords;
	vec3 Ray;
} fs_in;

uniform sampler2D interiorMap;
uniform sampler2D woodMap;
uniform bool background;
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

// The atlas contains three rows of three wall textures, starting at the top left.
vec3 InteriorColor(vec3 hit, vec3 normal, vec2 cell)
{
	// Drop the coordinate that is constant on the selected plane.
	vec2 uv = hit.xy;
	if (normal.x != 0.0)
	{
		uv = vec2(-hit.z / roomDepth, hit.y);
		if (normal.x < 0.0)
			uv.x = 1.0 - uv.x;
	}
	else if (normal.y != 0.0)
		uv = vec2(hit.x, -hit.z / roomDepth);

	// Keep each room fixed to its cell. Give its left and right walls
	// different furnishings from the wall directly opposite the window.
	float room = mod(2.0 * cell.x + 5.0 * cell.y, 9.0);
	float wall = room;
	if (normal.x != 0.0)
	{
		// Bookshelves, doors and fireplaces sit flush against a side wall.
		const float sideWalls[4] = float[4](1.0, 3.0, 6.0, 8.0);
		int side = int(mod(room + normal.x, 4.0));
		if (sideWalls[side] == room)
			side = (side + 1) % 4;
		wall = sideWalls[side];
	}
	vec2 tile = vec2(mod(wall, 3.0), floor(wall / 3.0));
	// Inset the lookup to avoid sampling the adjacent tile.
	vec2 atlasUV = (tile + mix(vec2(0.01), vec2(0.99), vec2(uv.x, 1.0 - uv.y))) / 3.0;
	vec3 color = texture(interiorMap, atlasUV).rgb;
	vec3 floorColor = texture(woodMap, uv).rgb;

	if (normal.y > 0.0)
		color = floorColor * 0.72;
	else if (normal.y < 0.0)
		color = vec3(0.57, 0.55, 0.52);
	else if (normal.x != 0.0)
		color *= 0.78;

	// Approximate the darker corners where two surfaces meet.
	vec2 margin = min(uv, 1.0 - uv);
	color *= 0.58 + 0.42 * smoothstep(0.0, 0.20, min(margin.x, margin.y));
	vec3 light = mod(room, 2.0) == 0.0 ? vec3(1.1, 1.0, 0.9) : vec3(0.69, 0.79, 0.94);
	return color * light;
}

void main()
{
	if (background)
	{
		float height = normalize(fs_in.Ray).y;
		vec3 horizon = vec3(0.82, 0.91, 0.96);
		vec3 sky = mix(horizon, vec3(0.36, 0.53, 0.76), smoothstep(0.0, 0.45, height));
		vec3 ground = vec3(0.42, 0.41, 0.39);
		FragColor = vec4(mix(ground, sky, smoothstep(-0.035, 0.01, height)), 1.0);
		return;
	}

	vec2 cell = floor(fs_in.TexCoords);
	vec2 window = fract(fs_in.TexCoords);

	// Flat reference: paste the back wall directly onto the window.
	vec3 normal = vec3(0.0, 0.0, 1.0);
	vec3 hit = vec3(window, -roomDepth);
	if (interiorMapping)
		hit = IntersectRoom(window, fs_in.Ray, normal);

	vec3 interior = InteriorColor(hit, normal, cell);

	// Only the thin dividers between rooms lie on the facade.
	vec2 border = min(window, 1.0 - window);
	float edge = min(border.x, border.y);
	float width = fwidth(edge);
	float opening = smoothstep(0.006 - 0.5 * width, 0.006 + 0.5 * width, edge);
	FragColor = vec4(mix(vec3(0.09, 0.07, 0.06), interior, opening), 1.0);
}
