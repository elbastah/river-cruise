#version 330 core

in vec2 uv;

uniform sampler2D sourceTexture;
uniform vec2 direction;		// one texel across, or one texel down

out vec3 finalColor;

void main()
{
	vec3 sum = texture(sourceTexture, uv).rgb;
	for (int i = 1; i < 5; i++)
	{
		sum += texture(sourceTexture, uv + direction * float(i)).rgb;
		sum += texture(sourceTexture, uv - direction * float(i)).rgb;
	}
	finalColor = sum / 9.0;
}