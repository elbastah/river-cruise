#version 330 core

in vec2 uv;
in vec3 worldPosition;
in vec3 worldNormal;

out vec3 finalColor;

uniform sampler2D textureSampler;
uniform vec3 lightPosition;
uniform vec3 lightIntensity;

const float pi = 3.14159265359;
const float exposure = 500;
const float ambient = 0.2;

void main()
{
    vec4 texel = texture(textureSampler, uv);
   	if (texel.a < 0.5)
   	    discard;

    vec3 color = texel.rgb;

	// lighting, tone mapping, gamma correction
	vec3 r = lightPosition - worldPosition;

    // fix colourless canopy
	vec3 n = normalize(worldNormal);
    	if (!gl_FrontFacing)
    		n = -n;
    float shade = ambient + max(0.0, dot(n, normalize(r)));

	finalColor = (color / pi) * shade * lightIntensity / (4*pi*dot(r, r));

	finalColor = finalColor*exposure;
	finalColor = finalColor / (1.0 + finalColor);
	finalColor = pow(finalColor, vec3(1.0 / 2.2));
}