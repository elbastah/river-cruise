#version 330 core

in vec2 uv;

uniform sampler2D sceneTexture;

out vec3 finalColor;

void main()
{
	finalColor = texture(sceneTexture, uv).rgb;
}