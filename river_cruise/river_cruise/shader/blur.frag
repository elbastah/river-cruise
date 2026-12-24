#version 330 core

in vec2 uv;

uniform sampler2D sourceTexture;
uniform vec2 direction;		// one texel across, or one texel down

out vec3 finalColor;

// A Gaussian weights
const float weight[5] = float[](0.2241736, 0.1921161, 0.1209209, 0.0558982, 0.0189781);

void main()
{
	vec3 sum = texture(sourceTexture, uv).rgb * weight[0];
	for (int i = 1; i < 5; i++)
	{
		sum += texture(sourceTexture, uv + direction * float(i)).rgb * weight[i];
		sum += texture(sourceTexture, uv - direction * float(i)).rgb * weight[i];
	}
	finalColor = sum;
}