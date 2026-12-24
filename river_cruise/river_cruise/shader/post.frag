#version 330 core

in vec2 uv;

uniform sampler2D sceneTexture;
uniform sampler2D bloomTexture;

out vec3 finalColor;

void main()
{
	// glow added on top
	finalColor = texture(sceneTexture, uv).rgb + texture(bloomTexture, uv).rgb;
}