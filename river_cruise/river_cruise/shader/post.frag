#version 330 core

in vec2 uv;

uniform sampler2D sceneTexture;
uniform sampler2D bloomTexture;
uniform sampler2D tracedTexture;
uniform sampler2D tracedDepth;
uniform sampler2D sceneDepth;
uniform sampler2D occlusionTexture;

out vec3 finalColor;

void main()
{
	vec3 scene = texture(sceneTexture, uv).rgb * texture(occlusionTexture, uv).r;

	if (texture(tracedDepth, uv).r < texture(sceneDepth, uv).r)
	{
		vec4 traced = texture(tracedTexture, uv);
		scene = mix(scene, traced.rgb, traced.a);
	}

	finalColor = scene + texture(bloomTexture, uv).rgb;
}