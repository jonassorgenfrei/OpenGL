#version 330 core
out vec4 FragColor;

in VS_OUT {
	vec3 FragPos;			// world-space vertex position
	vec3 Normal;
	vec2 TexCoords;
	vec4 FragPosLightSpace; // world-space vertex position transformed to light space
} fs_in;

uniform sampler2D diffuseTexture;
uniform sampler2D shadowMap;
uniform sampler2DShadow filteredShadowMap;

uniform vec3 lightPos;
uniform vec3 viewPos;
uniform int technic;
uniform float near_plane;
uniform float far_plane;
uniform float lightFrustumWidth;
uniform float lightWidth;
uniform bool cookie;

float shadowCalculationPCF(vec2 uv, float receiverDepth)
{
	// Average nine depth comparisons, not nine depth values.
	vec2 texelSize = 1.0 / vec2(textureSize(shadowMap, 0));
	float shadow = 0.0;
	for (int x = -1; x <= 1; ++x)
	{
		for (int y = -1; y <= 1; ++y)
		{
			vec2 sampleUV = uv + vec2(x, y) * texelSize;
			if (technic == 3)
			{
				// GL_LEQUAL returns visibility. GL_LINEAR blends neighboring comparisons.
				shadow += 1.0 - texture(filteredShadowMap, vec3(sampleUV, receiverDepth));
			}
			else
			{
				float depth = texture(shadowMap, sampleUV).r;
				shadow += receiverDepth > depth ? 1.0 : 0.0;
			}
		}
	}
	return shadow / 9.0;
}

// Spread samples over a disk using the golden angle. The square root gives
// equal area to each ring as we move away from the center.
vec2 diskOffset(int i, int count)
{
	float angle = float(i) * 2.399963;
	return sqrt(float(i) / float(count)) * vec2(cos(angle), sin(angle));
}

float shadowCalculationPCSS(vec3 projCoords, float receiverDepth, vec2 depthSlope)
{
	// 1. Search for blockers. Orthographic depth is linear, so undo the
	// near/far mapping before measuring distances from the light.
	float receiverDistance = mix(near_plane, far_plane, projCoords.z);
	float lightRadiusUV = 0.5 * lightWidth / lightFrustumWidth;
	float searchRadius = lightRadiusUV * (receiverDistance - near_plane) / receiverDistance;
	float blockerDistance = 0.0;
	int blockers = 0;
	for (int i = 0; i < 32; ++i)
	{
		vec2 offset = diskOffset(i, 32) * searchRadius;
		float depth = texture(shadowMap, projCoords.xy + offset).r;
		// Follow the receiver plane so a sloping floor does not block itself.
		if (depth < receiverDepth + dot(depthSlope, offset))
		{
			blockerDistance += mix(near_plane, far_plane, depth);
			++blockers;
		}
	}
	if (blockers == 0)
		return 0.0;
	blockerDistance /= float(blockers);

	// 2. Chapter 05, PCSS: w_p = (d_r - d_o) * w_l / d_o.
	// At contact the penumbra vanishes. A wider light makes it grow faster.
	float penumbraWidth = (receiverDistance - blockerDistance) * lightWidth / blockerDistance;
	float filterRadius = 0.5 * max(penumbraWidth, 0.0) / lightFrustumWidth;

	// 3. Filter comparisons over the estimated penumbra.
	float shadow = 0.0;
	for (int i = 0; i < 64; ++i)
	{
		vec2 offset = diskOffset(i, 64) * filterRadius;
		float depth = texture(shadowMap, projCoords.xy + offset).r;
		shadow += receiverDepth + dot(depthSlope, offset) > depth ? 1.0 : 0.0;
	}
	return shadow / 64.0;
}

float shadowCalculation(vec3 projCoords, vec3 normal, vec3 lightDir, vec2 depthSlope)
{
	// Keep the raw comparison to make shadow acne visible.
	if (technic == 0)
		return projCoords.z > texture(shadowMap, projCoords.xy).r ? 1.0 : 0.0;

	float bias = max(0.01 * (1.0 - dot(normal, lightDir)), 0.002);
	float receiverDepth = projCoords.z - bias;
	if (technic == 1)
		return receiverDepth > texture(shadowMap, projCoords.xy).r ? 1.0 : 0.0;
	if (technic == 2 || technic == 3)
		return shadowCalculationPCF(projCoords.xy, receiverDepth);
	return shadowCalculationPCSS(projCoords, receiverDepth, depthSlope);
}

void main()
{
	vec3 color = texture(diffuseTexture, fs_in.TexCoords).rgb;
	vec3 normal = normalize(fs_in.Normal);
	vec3 lightDir = normalize(lightPos - fs_in.FragPos);
	vec3 viewDir = normalize(viewPos - fs_in.FragPos);
	vec3 halfwayDir = normalize(lightDir + viewDir);
	vec3 lightColor = vec3(0.6);
	vec3 ambient = 0.3 * color;
	vec3 diffuse = max(dot(lightDir, normal), 0.0) * lightColor;
	vec3 specular = pow(max(dot(normal, halfwayDir), 0.0), 64.0) * lightColor;

	// Transform from light clip space to texture coordinates in [0, 1].
	vec3 projCoords = fs_in.FragPosLightSpace.xyz / fs_in.FragPosLightSpace.w;
	projCoords = projCoords * 0.5 + 0.5;
	// The tangent plane in (u, v, depth) gives the depth change per UV offset.
	vec3 plane = cross(dFdx(projCoords), dFdy(projCoords));
	vec2 depthSlope = abs(plane.z) > 1e-10 ? -plane.xy / plane.z : vec2(0.0);

	// Outside the map, including beyond the far plane, there is no recorded shadow.
	bool inside = all(greaterThanEqual(projCoords, vec3(0.0))) && all(lessThanEqual(projCoords, vec3(1.0)));
	float shadow = inside ? shadowCalculation(projCoords, normal, lightDir, depthSlope) : 0.0;

	// Project a procedural window cookie with the same UVs as the shadow map.
	// Only direct light passes through the four panes. Ambient light remains.
	float transmission = 1.0;
	if (cookie)
	{
		vec2 distanceToBar = abs(projCoords.xy - 0.5);
		transmission = inside ? smoothstep(0.008, 0.012, min(distanceToBar.x, distanceToBar.y)) : 0.0;
	}
	vec3 lighting = (ambient + transmission * (1.0 - shadow) * (diffuse + specular)) * color;
	FragColor = vec4(lighting, 1.0);
}
