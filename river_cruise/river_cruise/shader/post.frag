#version 330 core

in vec2 uv;

uniform sampler2D sceneTexture;
uniform sampler2D bloomTexture;
uniform sampler2D occlusionTexture;

out vec3 finalColor;

void main()
{
	// occlusion
	vec3 scene = texture(sceneTexture, uv).rgb * texture(occlusionTexture, uv).r;
	// glow on top
	finalColor = scene + texture(bloomTexture, uv).rgb;
}