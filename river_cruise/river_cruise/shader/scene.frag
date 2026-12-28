#version 330 core

in vec2 uv;
in vec3 worldPosition;
in vec3 worldNormal;

layout(location = 0) out vec3 finalColor;
layout(location = 1) out vec3 normalColor;

uniform sampler2D textureSampler;
uniform vec3 lightPosition;
uniform vec3 lightIntensity;
uniform mat4 lightVP;
uniform sampler2D shadowMap;
uniform float shadowed;
uniform vec2 hazeRange;
uniform vec3 hazeColour;
uniform vec3 cameraPosition;
uniform float glossy;

const float pi = 3.14159265359;
const float exposure = 500;
const float ambient = 0.08;

// the Phong exponent, n
const float shininess = 150.0;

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
    float sun = max(0.0, dot(n, normalize(r)));

    // is anything standing between this point and the sun
    float shadow = 1.0;
    if (shadowed > 0.5)
    {
        vec4 lightProjection = lightVP * vec4(worldPosition, 1);
        vec3 ndc = lightProjection.xyz / lightProjection.w;
        if (abs(ndc.x) <= 1.0 && abs(ndc.y) <= 1.0 && abs(ndc.z) <= 1.0)
        {
            vec3 depth = (ndc * 0.5f) + 0.5f;
            // average pixel light with neighbours for better shadows
            vec2 step = 1.0 / vec2(textureSize(shadowMap, 0));
            float sum = 0.0;
            for (int y = -1; y <= 1; y++)
                for (int x = -1; x <= 1; x++)
                {
                    float existingDepth = texture(shadowMap, depth.xy + vec2(x, y) * step).r;
                    sum += (depth.z >= existingDepth + 2e-3) ? ambient : 1.0;
                }
            shadow = sum / 9.0;
        }
    }

    // only the sun is blocked; the ambient term is skylight, which is not
    float shade = ambient + sun * shadow;

		// Blinn-Phong specular
    	vec3 specular = vec3(0.0);
        		if (glossy > 0.0)
        		{
        			// anti mipmap blur the texture with distance
                    float centre = textureLod(textureSampler, uv, 0.0).g;
                    float across = textureLod(textureSampler, uv + vec2(0.02, 0.0), 0.0).g;
                    float along = textureLod(textureSampler, uv + vec2(0.0, 0.02), 0.0).g;
                    vec3 ripple = normalize(n + 30.0 * vec3(centre - across, 0.0, centre - along));
        			vec3 halfway = normalize(normalize(r) + normalize(cameraPosition - worldPosition));
        			specular = vec3(((shininess + 2.0) / (2.0 * pi)) * glossy
                        * pow(max(dot(ripple, halfway), 0.0), shininess)
                        * max(0.0, (shadow - ambient) / (1.0 - ambient)));
        		}

    	finalColor = ((color / pi) * shade + specular) * lightIntensity / (4*pi*dot(r, r));

	finalColor = finalColor*exposure;
	finalColor = finalColor / (1.0 + finalColor);
	finalColor = pow(finalColor, vec3(1.0 / 2.2));

	// the air thickens with distance, so the far dunes fade instead of being cut off
	if (hazeRange.y > hazeRange.x) {
		float depth = 1.0 / gl_FragCoord.w;
		finalColor = mix(finalColor, hazeColour, smoothstep(hazeRange.x, hazeRange.y, depth));
	}
	normalColor = n * 0.5 + 0.5;
}