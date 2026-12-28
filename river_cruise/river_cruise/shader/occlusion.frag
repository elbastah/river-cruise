#version 330 core

in vec2 uv;

uniform sampler2D normalTexture;
uniform sampler2D depthTexture;
uniform mat4 view;
uniform mat4 projection;

out float occlusion;

const float radius = 1.0;
const float strength = 3.0;

vec3 viewPoint(vec2 at, float depth)
{
	float z = -projection[3][2] / (depth * 2.0 - 1.0 + projection[2][2]);
	vec2 ndc = (at * 2.0 - 1.0) * -z;
	return vec3(ndc.x / projection[0][0], ndc.y / projection[1][1], z);
}

void main()
{
	float depth = texture(depthTexture, uv).r;
	if (depth >= 1.0)
	{
		occlusion = 1.0;
		return;
	}

	vec3 here = viewPoint(uv, depth);
	vec3 n = mat3(view) * normalize(texture(normalTexture, uv).rgb * 2.0 - 1.0);
	vec2 reach = min(radius / (3.0 * -here.z), 0.014)
		* vec2(projection[0][0], projection[1][1]);

	float sum = 0.0;
	for (int y = 0; y < 4; y++)
		for (int x = 0; x < 4; x++)
		{
			vec2 at = clamp(uv + (vec2(x, y) - 1.5) * reach, 0.0, 1.0);
			float other = texture(depthTexture, at).r;
			if (other >= 1.0)
				continue;

			vec3 to = viewPoint(at, other) - here;
			float away = length(to);
			if (away > 0.0001)
				sum += max(0.0, dot(to / away, n)) * radius / (radius + away);
		}

	occlusion = 1.0 - strength * sum / 16.0;
}