#version 330 core

in vec2 uv;

uniform sampler2D sceneTexture;
uniform sampler2D bloomTexture;
uniform sampler2D tracedTexture;

out vec3 finalColor;

void main()
{
	vec4 traced = texture(tracedTexture, uv);
	vec3 scene = mix(texture(sceneTexture, uv).rgb, traced.rgb, traced.a);
	finalColor = scene + texture(bloomTexture, uv).rgb;
}