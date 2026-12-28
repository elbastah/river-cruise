#include <raytracer.h>

#include <cmath>
#include <thread>

static const float pi = 3.14159265359f;

// mirror scene.frag
static const float ambient = 0.08f;
static const float exposure = 500.0f;
static const float shininess = 60.0f;

// the rendered sky and water, with gamma, the tone map and the exposure undone
static const glm::vec3 skyRadiance = glm::vec3(0.8688f, 0.9719f, 1.1254f) / exposure;
static const glm::vec3 waterRadiance = glm::vec3(0.1230f, 0.1846f, 0.1489f) / exposure;

static const glm::vec3 albedo(0.55f);
static const float glossy = 0.15f;
static const float reflectivity = 0.35f;
static const int maxDepth = 1;

// the sun as a volume rather than a point
static const float lightRadius = 400.0f;
static const int shadowRays = 8;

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

// shadow rays spread over the cone the light subtends, averaged
static float lightVisibility(glm::vec3 point, glm::vec3 normal,
	const std::vector<glm::vec4> &spheres, glm::vec3 lightPosition)
{
	glm::vec3 sw = lightPosition - point;
	float squared = glm::dot(sw, sw);
	sw = sw / sqrtf(squared);
	glm::vec3 su = glm::normalize(glm::cross(
		fabsf(sw.x) > 0.1f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f), sw));
	glm::vec3 sv = glm::cross(sw, su);

	float cosMax = sqrtf(glm::max(1.0f - lightRadius * lightRadius / squared, 0.0f));

	int lit = 0;
	for (int i = 0; i < shadowRays; i++)
	{
		float spin = i * (3.0f - sqrtf(5.0f)) * 0.5f;
		float cosA = 1.0f - (i + 0.5f) / shadowRays * (1.0f - cosMax);
		float sinA = sqrtf(1.0f - cosA * cosA);
		float phi = 2.0f * pi * (spin - floorf(spin));

		float ignored;
		if (nearestSphere(spheres, point + normal * 0.001f, glm::normalize(
			su * (cosf(phi) * sinA) + sv * (sinf(phi) * sinA) + sw * cosA), ignored) < 0)
			lit++;
	}
	return lit / (float)shadowRays;
}

static glm::vec3 traceRay(glm::vec3 origin, glm::vec3 direction,
	const std::vector<glm::vec4> &spheres,
		glm::vec3 lightPosition, glm::vec3 lightIntensity, int depth, bool &anything, float &distance)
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
	distance = t;

	glm::vec3 point = origin + direction * t;
	glm::vec3 normal = glm::normalize(point - glm::vec3(spheres[hit]));
	glm::vec3 oriented = glm::dot(normal, direction) < 0.0f ? normal : -normal;
	glm::vec3 toLight = lightPosition - point;
	glm::vec3 l = glm::normalize(toLight);

	float visible = lightVisibility(point, oriented, spheres, lightPosition);

	glm::vec3 halfway = glm::normalize(l - direction);
	float specular = ((shininess + 2.0f) / (2.0f * pi)) * glossy
		* powf(glm::max(glm::dot(normal, halfway), 0.0f), shininess);

	float diffuse = ambient + visible * glm::max(glm::dot(oriented, l), 0.0f);
	glm::vec3 colour = (albedo / pi * diffuse + glm::vec3(specular * visible))
		* lightIntensity / (4.0f * pi * glm::dot(toLight, toLight));

	if (depth < maxDepth)
	{
		glm::vec3 bounced = direction - 2.0f * glm::dot(direction, normal) * normal;
		bool ignored = false;
		float alsoIgnored;
		colour += reflectivity * traceRay(point + normal * 0.001f, bounced, spheres,
			lightPosition, lightIntensity, depth + 1, ignored, alsoIgnored);
	}

	return colour;
}

// the same number the depth buffer holds, so the two can be compared
static float windowDepth(glm::mat4 projection, float viewZ)
{
	float clip = projection[2][2] * viewZ + projection[3][2];
	return (clip / -viewZ) * 0.5f + 0.5f;
}

void traceFrame(std::vector<unsigned char> &pixels, std::vector<float> &depths,
	int width, int height, glm::mat4 view, glm::mat4 projection,
	glm::vec3 lightPosition, glm::vec3 lightIntensity,
	const std::vector<glm::vec4> &spheres)
{
	pixels.assign((size_t)width * height * 4, 0);
	depths.assign((size_t)width * height, 1.0f);

	glm::vec3 right(view[0][0], view[1][0], view[2][0]);
	glm::vec3 upward(view[0][1], view[1][1], view[2][1]);
	glm::vec3 forward(-view[0][2], -view[1][2], -view[2][2]);

	glm::mat3 rotation(right, upward, -forward);
	glm::vec3 eye = -rotation * glm::vec3(view[3]);

	float tanHalf = 1.0f / projection[1][1];
	float aspect = projection[1][1] / projection[0][0];

	auto band = [&](int first, int stride)
	{
		for (int y = first; y < height; y += stride)
		    {
		    float ndcY = ((y + 0.5f) / height) * 2.0f - 1.0f;
		    for (int x = 0; x < width; x++)
		    {
		    	float ndcX = ((x + 0.5f) / width) * 2.0f - 1.0f;
		    	glm::vec3 direction = glm::normalize(forward
		    		+ right * (ndcX * tanHalf * aspect)
		    		+ upward * (ndcY * tanHalf));

		    	size_t at = ((size_t)y * width + x) * 4;

		    	bool anything = false;
		    	float t = 0.0f;
		    	glm::vec3 colour = traceRay(eye, direction, spheres,
		    		lightPosition, lightIntensity, 0, anything, t);

		    	if (!anything)
		    	{
		    		float water;
		    		if (!hitWater(eye, direction, water))
		    			continue;

		    		glm::vec3 surface = eye + direction * water;
		    		bool close = false;
		    		for (size_t i = 0; i < spheres.size() && !close; i++)
		    			close = glm::distance(surface, glm::vec3(spheres[i])) < spheres[i].w * 6.0f;
		    		if (!close)
		    			continue;

		    		float visible = lightVisibility(surface, glm::vec3(0.0f, 1.0f, 0.0f),
		    			spheres, lightPosition);
		    		if (visible >= 1.0f)
		    			continue;

		    		pixels[at + 3] = (unsigned char)((1.0f - visible) * (1.0f - ambient) * 255.0f);
		    		depths[(size_t)y * width + x] = windowDepth(projection,
		    			-water * glm::dot(direction, forward)) - 1e-3f;
		    		continue;
		    	}

		    	colour = colour * exposure;
		    	colour = colour / (1.0f + colour);
		    	colour = glm::pow(colour, glm::vec3(1.0f / 2.2f));

		    	pixels[at + 0] = (unsigned char)(glm::min(colour.r, 1.0f) * 255.0f);
		    	pixels[at + 1] = (unsigned char)(glm::min(colour.g, 1.0f) * 255.0f);
		    	pixels[at + 2] = (unsigned char)(glm::min(colour.b, 1.0f) * 255.0f);
		    	pixels[at + 3] = 255;
		    	depths[(size_t)y * width + x] = windowDepth(projection,
		    		-t * glm::dot(direction, forward));
		    }
		}
	};

	int count = (int)std::thread::hardware_concurrency();
	if (count < 1)
		count = 1;
	if (count > height)
		count = height;

	std::vector<std::thread> workers;
	for (int i = 0; i < count; i++)
		workers.push_back(std::thread(band, i, count));
	for (size_t i = 0; i < workers.size(); i++)
		workers[i].join();
}