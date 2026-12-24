#version 330 core

in vec2 uv;

uniform sampler2D sceneTexture;

out vec3 finalColor;

// only applies to water highlight, nothing else clears the thresh
const float bloomThreshold = 0.93;

void main()
{
	vec3 scene = texture(sceneTexture, uv).rgb;
	finalColor = max(scene - bloomThreshold, vec3(0.0)) / (1.0 - bloomThreshold);
}