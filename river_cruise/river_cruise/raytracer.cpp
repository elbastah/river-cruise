#include <raytracer.h>

#include <cmath>

static const float pi = 3.14159265359f;

// mirror scene.frag
static const float ambient = 0.08f;
static const float exposure = 500.0f;

// the rendered sky and water, with gamma, the tone map and the exposure undone
static const glm::vec3 skyRadiance = glm::vec3(0.8688f, 0.9719f, 1.1254f) / exposure;
static const glm::vec3 waterRadiance = glm::vec3(0.1230f, 0.1846f, 0.1489f) / exposure;

static const float reflectivity = 0.8f;
static const int maxDepth = 2;

// lecture 8 slides 17 to 21
static bool hitSphere(glm::vec3 origin, glm::vec3 direction, glm::vec4 sphere, float &t)
{
	glm::vec3 oc = origin - glm::vec3(sphere);
	float b = 2.0f * glm::dot(direction, oc);
	float c = glm::dot(oc, oc) - sphere.w * sphere.w;
	float discriminant = b * b - 4.0f * c;
	if (discriminant < 0.0f)
		return false;

	float root = sqrtf(discriminant);
	t = (-b - root) * 0.5f;
	if (t < 0.001f)
		t = (-b + root) * 0.5f;
	return t > 0.001f;
}

static int nearestSphere(const std::vector<glm::vec4> &spheres,
	glm::vec3 origin, glm::vec3 direction, float &t)
{
	int nearest = -1;
	t = 0.0f;
	for (size_t i = 0; i < spheres.size(); i++)
	{
		float hit;
		if (hitSphere(origin, direction, spheres[i], hit) && (nearest < 0 || hit < t))
		{
			nearest = (int)i;
			t = hit;
		}
	}
	return nearest;
}

static bool hitWater(glm::vec3 origin, glm::vec3 direction, float &t)
{
	if (direction.y >= 0.0f)
		return false;
	t = -origin.y / direction.y;
	return t > 0.001f;
}

static glm::vec3 traceRay(glm::vec3 origin, glm::vec3 direction,
	const std::vector<glm::vec4> &spheres,
	glm::vec3 lightPosition, glm::vec3 lightIntensity, int depth, bool &anything)
{
	float t;
	int hit = nearestSphere(spheres, origin, direction, t);

	if (hit < 0)
	{
		float water;
		if (depth > 0 && hitWater(origin, direction, water))
			return waterRadiance;
		if (depth > 0)
			return skyRadiance;
		return glm::vec3(0.0f);
	}

	anything = true;

	glm::vec3 point = origin + direction * t;
	glm::vec3 normal = glm::normalize(point - glm::vec3(spheres[hit]));
	glm::vec3 toLight = lightPosition - point;

	float shade = ambient + glm::max(glm::dot(normal, glm::normalize(toLight)), 0.0f);
	glm::vec3 colour = (glm::vec3(0.55f) / pi) * shade
		* lightIntensity / (4.0f * pi * glm::dot(toLight, toLight));

	if (depth < maxDepth)
	{
		glm::vec3 bounced = direction - 2.0f * glm::dot(direction, normal) * normal;
		bool ignored = false;
		glm::vec3 mirrored = traceRay(point + normal * 0.001f, bounced, spheres,
			lightPosition, lightIntensity, depth + 1, ignored);
		colour += reflectivity * mirrored;
	}

	return colour;
}

void traceFrame(std::vector<unsigned char> &pixels, int width, int height,
	glm::mat4 view, glm::mat4 projection,
	glm::vec3 lightPosition, glm::vec3 lightIntensity,
	const std::vector<glm::vec4> &spheres)
{
	pixels.assign((size_t)width * height * 4, 0);

	glm::vec3 right(view[0][0], view[1][0], view[2][0]);
	glm::vec3 upward(view[0][1], view[1][1], view[2][1]);
	glm::vec3 forward(-view[0][2], -view[1][2], -view[2][2]);

	glm::mat3 rotation(right, upward, -forward);
	glm::vec3 eye = -rotation * glm::vec3(view[3]);

	float tanHalf = 1.0f / projection[1][1];
	float aspect = projection[1][1] / projection[0][0];

	for (int y = 0; y < height; y++)
	{
		float ndcY = ((y + 0.5f) / height) * 2.0f - 1.0f;
		for (int x = 0; x < width; x++)
		{
			float ndcX = ((x + 0.5f) / width) * 2.0f - 1.0f;
			glm::vec3 direction = glm::normalize(forward
				+ right * (ndcX * tanHalf * aspect)
				+ upward * (ndcY * tanHalf));

			bool anything = false;
			glm::vec3 colour = traceRay(eye, direction, spheres,
				lightPosition, lightIntensity, 0, anything);
			if (!anything)
				continue;

			colour = colour * exposure;
			colour = colour / (1.0f + colour);
			colour = glm::pow(colour, glm::vec3(1.0f / 2.2f));

			size_t at = ((size_t)y * width + x) * 4;
			pixels[at + 0] = (unsigned char)(glm::min(colour.r, 1.0f) * 255.0f);
			pixels[at + 1] = (unsigned char)(glm::min(colour.g, 1.0f) * 255.0f);
			pixels[at + 2] = (unsigned char)(glm::min(colour.b, 1.0f) * 255.0f);
			pixels[at + 3] = 255;
		}
	}
}