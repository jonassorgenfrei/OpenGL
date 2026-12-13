#version 330 core
out vec4 FragColor;

// G-buffer Input
uniform sampler2D gPosition;
uniform sampler2D gNormal;
uniform sampler2D gAlbedoSpec;

struct Light {
	vec3 Position;
	vec3 Color;

	float Linear;
	float Quadratic;
	float Radius;
};

const int NR_LIGHTS = 32;
uniform Light lights[NR_LIGHTS];
uniform vec3 viewPos;
uniform float specularPower;
uniform float ambientIntensity;
// -1 evaluates every light in a fullscreen pass; otherwise shade one light volume.
uniform int lightIndex;

vec3 calculatePointLight(Light light, vec3 position, vec3 normal,
	vec3 albedo, float specularIntensity, vec3 viewDir)
{
	vec3 toLight = light.Position - position;
	float distance = length(toLight);
	if (distance >= light.Radius)
		return vec3(0.0);

	vec3 lightDir = toLight / max(distance, 0.0001);
	float diffuseFactor = max(dot(normal, lightDir), 0.0);
	vec3 diffuse = diffuseFactor * albedo * light.Color;
	vec3 specular = vec3(0.0);
	if (diffuseFactor > 0.0) {
		vec3 halfwayDir = normalize(lightDir + viewDir);
		float spec = pow(max(dot(normal, halfwayDir), 0.0), specularPower);
		specular = light.Color * spec * specularIntensity;
	}
	float attenuation = 1.0 / (1.0 + light.Linear * distance
		+ light.Quadratic * distance * distance);
	return (diffuse + specular) * attenuation;
}

void main() {
	// Identical texel lookup and BRDF for the fullscreen quad and volume spheres.
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	vec3 position = texelFetch(gPosition, pixel, 0).rgb;
	vec3 normal = texelFetch(gNormal, pixel, 0).rgb;
	vec4 material = texelFetch(gAlbedoSpec, pixel, 0);
	if (dot(normal, normal) < 0.0001) {
		FragColor = vec4(0.0, 0.0, 0.0, 1.0);
		return;
	}
	normal = normalize(normal);
	vec3 viewDir = normalize(viewPos - position);
	// Volumes accumulate only direct light; a separate pass adds ambient once.
	vec3 lighting = lightIndex < 0 ? material.rgb * ambientIntensity : vec3(0.0);
	int firstLight = lightIndex < 0 ? 0 : lightIndex;
	int endLight = lightIndex < 0 ? NR_LIGHTS : lightIndex + 1;
	for (int i = firstLight; i < endLight; ++i)
		lighting += calculatePointLight(lights[i], position, normal,
			material.rgb, material.a, viewDir);
	FragColor = vec4(lighting, 1.0);
}
