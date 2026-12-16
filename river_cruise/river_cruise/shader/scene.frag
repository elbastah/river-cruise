#version 330 core

in vec2 uv;
in vec3 worldPosition;
in vec3 worldNormal;

out vec3 finalColor;

uniform sampler2D textureSampler;
uniform vec3 lightPosition;
uniform vec3 lightIntensity;

const float pi = 3.14159265359;
const float exposure = 500;

void main()
{
	vec3 color = texture(textureSampler, uv).rgb;

	// lighting, tone mapping, gamma correction
	vec3 r = lightPosition - worldPosition;
	finalColor = (color / pi) * (max(0.0, dot(normalize(worldNormal), normalize(r)))) * lightIntensity / (4*pi*dot(r, r));

	finalColor = finalColor*exposure;
	finalColor = finalColor / (1.0 + finalColor);
	finalColor = pow(finalColor, vec3(1.0 / 2.2));
}