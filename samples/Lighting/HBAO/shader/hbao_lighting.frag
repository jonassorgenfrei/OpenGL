#version 330 core
out vec4 FragColor;

in vec2 TexCoords;

uniform sampler2D gPosition;
uniform sampler2D gNormal;

uniform sampler2D hbao;
uniform bool useHBAO;

struct Light {
	vec3 Position;
	vec3 Color;

	float Linear;
	float Quadratic;
};

uniform Light light;

void main()
{
	// retrieve data from gbuffer
	vec3 FragPos = texture(gPosition, TexCoords).rgb;
	if (FragPos.z >= 0.0)
	{
		FragColor = vec4(0.0, 0.0, 0.0, 1.0);
		return;
	}
	vec3 Normal = texture(gNormal, TexCoords).rgb;
	vec3 Diffuse = vec3(0.95);
	float AmbientOcclusion = useHBAO ? texture(hbao, TexCoords).r : 1.0;

	// then calculate lighting as usual
	vec3 ambient = vec3(0.3 * Diffuse * AmbientOcclusion);
	// add occlusion factor
	vec3 lighting = ambient;
	vec3 viewDir = normalize(-FragPos); // viewpos is (0.0.0) in view-space

	// diffuse
	vec3 lightDir = normalize(light.Position - FragPos);
	vec3 diffuse = max(dot(Normal, lightDir), 0.0) * Diffuse * light.Color;

	// specular
	vec3 halfwayDir = normalize(lightDir + viewDir);
	float spec = pow(max(dot(Normal, halfwayDir), 0.0), 8.0);
	vec3 specular = light.Color * spec;

	// attenuation
	float distance = length(light.Position - FragPos);
	float attenuation = 1.0 / (1.0 + light.Linear * distance + light.Quadratic * distance * distance);
	diffuse *= attenuation;
	specular *= attenuation;
	lighting += diffuse + specular;

	FragColor = vec4(lighting, 1.0);
}
