#version 330 core

in vec2 uv;

uniform sampler2D depthTexture;
uniform mat4 projection;
uniform mat4 inverseProjection;
uniform vec3 kernel[16];
uniform float turn[16];

out vec3 finalColor;

// How far around a point to look
const float radius = 0.5;

vec3 viewPosition(vec2 at)
{
	float z = texture(depthTexture, at).r;
	vec4 clip = vec4(at * 2.0 - 1.0, z * 2.0 - 1.0, 1.0);
	vec4 view = inverseProjection * clip;
	return view.xyz / view.w;
}

void main()
{
	// the sky is at the far plane and has no surface to occlude
	if (texture(depthTexture, uv).r >= 1.0)
	{
		finalColor = vec3(1.0);
		return;
	}

	vec3 here = viewPosition(uv);

    vec3 normal = normalize(cross(dFdx(here), dFdy(here)));
    if (normal.z < 0.0)
    	normal = -normal;

    // each fragment turns set by an angle from a 4x4 tile.
    float angle = turn[int(gl_FragCoord.x) % 4 + 4 * (int(gl_FragCoord.y) % 4)];
    vec3 sideways = vec3(cos(angle), sin(angle), 0.0);
    vec3 along = normalize(sideways - normal * dot(sideways, normal));
    mat3 hemisphere = mat3(along, cross(normal, along), normal);

	float blocked = 0.0;
	for (int i = 0; i < 16; i++)
	{
		vec3 at = here + hemisphere * kernel[i] * radius;

		// where that sample lands on screen and what is drawn there
		vec4 screen = projection * vec4(at, 1.0);
		screen.xy = (screen.xy / screen.w) * 0.5 + 0.5;
		float drawn = viewPosition(screen.xy).z;

		// nearer the camera than the sample = something in the way
		float fade = clamp(radius / abs(here.z - drawn), 0.0, 1.0);
		if (drawn >= at.z + 0.02)
			blocked += fade;
	}

	finalColor = vec3(1.0 - blocked / 16.0);
}