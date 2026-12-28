#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/quaternion.hpp>

// GLTF model loader
#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <tiny_gltf.h>

#include <render/shader.h>
#include <raytracer.h>

#include <vector>
#include <iostream>
#include <iomanip>
#define _USE_MATH_DEFINES
#include <math.h>
#include <cstdlib>
#define BUFFER_OFFSET(i) ((char *)NULL + (i))

static GLFWwindow *window;
static int windowWidth = 1024;
static int windowHeight = 768;

static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode);
static void cursor_callback(GLFWwindow *window, double xpos, double ypos);

// Camera (in metres)
static glm::vec3 eye_center(0.0f, 1.2f, 0.0f);
static glm::vec3 up(0.0f, 1.0f, 0.0f);
// Mouse look, independent of boat
static const float lookYawRange = 1.5f;
static const float lookPitchRange = 1.2f;
static float lookYaw = 0.0f;
static float lookPitch = 0.0f;
static float FoV = 45.0f;
static float zNear = 0.1f;
static float zFar = 300.0f;

// Distance haze
static glm::vec2 hazeRange(300.0f, 600.0f);
static glm::vec3 hazeColour(0.706f, 0.725f, 0.749f);

// Lighting "sun", extremely high up to fix shadow dancing
static glm::vec3 lightOffset(600.0f, 2000.0f, 600.0f);
static glm::vec3 lightPosition = lightOffset;
static glm::vec3 lightIntensity(300000.0f, 261000.0f, 216000.0f);	// warm, low jungle sun

// lower these first if fps drops
static const float treeDrawDistance = 110.0f;
static const float bushDrawDistance = 80.0f;
static const float propDrawDistance = 650.0f;	// they dissolve in the haze first
static const int cactusChance = 4;		// per cent, per 5 m of bank, per side
static const int rockChance = 4;
static const int crocOnSandChance = 2;

static const int crocIdleAnim = 0;
static const int crocSleepAnim = 17;

// Shadow mapping
static const int shadowMapSize = 4096;
static int framebufferWidth = 0;
static int framebufferHeight = 0;
static const glm::vec3 lightUp(0.0f, 0.0f, 1.0f);
static const float shadowExtent = treeDrawDistance * 1.2f;
static const float depthNear = 2080.0f;
static const float depthFar = 2280.0f;
static glm::mat4 lightVP;

static GLuint depthFBO;
static GLuint depthTexture;
static GLuint depthProgramID;
static GLuint depthMatrixID;
static GLuint depthSamplerID;
static GLuint depthSkinnedID;
static GLuint depthJointMatricesID;

// boat
static glm::vec3 boatPosition(0.0f, 0.0f, 0.0f);
static float boatHeading = 0.0f;	// radians, 0 = facing -z
static float boatSpeed = 0.0f;
static float boatTurnRate = 0.0f;

// rowing, key press triggers impulse, drag slows the boat again
static const float rowImpulse = 0.9f;
static const float turnImpulse = 0.35f;
static const float maxSpeed = 6.5f;
static const float drag = 0.8f;
static const float turnDrag = 2.5f;
static const float maxTurnRate = 1.0f;

static const glm::vec3 oarPivotLeft(-0.378f, 0.667f, -0.650f);
static const glm::vec3 oarPivotRight(-0.358f, 0.693f, 0.642f);
static const float oarStrokeAngle = 0.40f;
static const float oarStrokeRate = 1.1f;
static const float oarTurnAngle = 0.55f;
static float oarPhase = 0.0f;

// once off animation. clock runs up from 0 while it plays, otherwise <0
// wait counts down to the next one, for the ones that start themselves
struct Event {
	float time;
	float wait;

	bool running() const { return time >= 0.0f; }
	void start() { time = 0.0f; }

	// true on the one frame it finishes
	bool advance(float deltaTime, float duration) {
		if (time < 0.0f)
			return false;

		time += deltaTime;
		if (time <= duration)
			return false;

		time = -1.0f;
		return true;
	}
};

// Shark fin, on a key press: it overtakes the boat, then sinks again
static const float finSpeed = 9.0f;
static const float finDuration = 6.0f;
static const float finBackDepth = 1.08f;
static const float finRise = 0.67f;
static const float finSideOffset = 2.4f;
static const float finTailOffset = -3.23f;
static const float finTailDrop = -0.13f;
static const float finTailSway = 0.32f;
static const float finTailRate = 3.2f;
static Event finEvent = { -1.0f, 0.0f };
static float finAlong = 0.0f;			// how far along the river it started
static float finAcross = 0.0f;			// and how far off the centre line

// scorpion and frog, key triggered
static const float crossDuration = 22.0f;
static const float crossNear = 70.0f;		// how far ahead it happens
static const float crossFrom = 4.5f;		// sets off from the sand, this far across
static const float crossStrike = 0.76f;		// how far across the sting lands
static const float crossBob = 0.05f;		// swimming motion, in frog lengths
static const float frogRide = -0.11f;		// how deep it floats: its legs reach up to 0.089
static const float scorpionSting = 9.5f;	// seconds into the scorpion's own 13.3 s clip
static const float frogScale = 0.5f;
static const float scorpionScale = 0.1f;

static Event crossEvent = { -1.0f, 0.0f };
static float crossAlong = 0.0f;
static float crossSide = 1.0f;			// which bank they set off from

// A flock, on a key press: it bursts out of the canopy ahead, spirals up over
// the river and climbs away
static const int flockCount = 5;
static const float flockDuration = 20.0f;
static const float flockTurns = 2.5f;		// the half turn leaves them on the far bank
static const float flockRadius = 8.0f;		// the circle is centred over the river
static const float flockCanopy = 6.0f;		// how deep in the trees they start
static const float flockLift = 10.0f;		// how far they climb getting clear of them
static const float flockAhead = 38.0f;		// how far ahead of the boat those trees are
static const float flockAway = 60.0f;		// metres the whole flock peels off by at the end
static const float flockSink = 4.0f;		// and how far it glides down on the way out
static const float flockEnter = 75.0f;		// and the matching distance they fly in from
static const float flockSpread = 0.2f;		// radians between one bird and the next
static const float birdScale = 2.0f;		// the model is 1.2 m across the wings
static const float flockBank = -0.45f;		// they circle left, so that wing drops
static const float flockFlapOffset = 0.23f;	// so they do not all flap together
static Event flockEvent = { -1.0f, 0.0f };
static float flockSide = 1.0f;			// which bank they came up from
static float flockAlong = 0.0f;			// where along the river they circle

// more birds crossing overhead
static const int flyoverMax = 3;
static const float flyoverDuration = 26.0f;
static const float flyoverSpeed = 20.0f;
static const float flyoverLow = 45.0f;
static const float flyoverHigh = 70.0f;
static const float flyoverGapMin = 12.0f;
static const float flyoverGapMax = 28.0f;
static const float flyoverElevation = 0.30f;
static const float flyoverGap = 4.0f;		// metres between one bird and the next
static int flyoverCount = 0;			// 0 when the sky is empty
static Event flyoverEvent = { -1.0f, 8.0f };	// the first one crosses after 8 s
static glm::vec3 flyoverStart(0.0f, 0.0f, 0.0f);
static glm::vec3 flyoverStep(0.0f, 0.0f, 0.0f);
static glm::vec3 flyoverOffset(0.0f, 0.0f, 0.0f);

// river
static const float riverHalfWidth = 4.0f;
static const float flowSpeed = 0.06f;

// The river is generated one segment at a time, boat can never reach the end
static const int segmentSteps = 30;		// 150 m of river per segment
static const int segmentsBehind = 3;		// kept built behind the boat
static const int segmentsAhead = 7;		// and in front of it
static const int segmentCount = segmentsBehind + segmentsAhead;
static const int riverSteps = segmentCount * segmentSteps;
static const float riverStepLength = 5.0f;
static const float bendRadius = 220.0f;		// how tight a bend is

static float riverOffset = 0.0f;		// metres of river already rolled past
static int riverSegment = 0;			// index of the oldest segment still built
static glm::vec3 riverEnd(0.0f, 0.0f, 0.0f);	// the far end, as it is grown
static float riverEndHeading = 0.0f;
static const float textureTileLength = 8.0f;	// metres of river per texture tile
static std::vector<glm::vec3> riverCentre;		// a point on the centre line
static std::vector<glm::vec3> riverRight;		// across the river, to the right

// river forks
static const int forkFirst = 1000000;		// TODO: temporarily placed ahead until bug fixed
static const int forkEvery = 7;
static const int forkSteps = 8;			// how long the branch takes to peel away
static const float forkRadius = 110.0f;
static const float forkChoose = 50.0f;		// metres past the split before the channels part
static const float forkCommit = 90.0f;		// and by here the boat has picked one
static std::vector<glm::vec3> branchCentre;
static std::vector<glm::vec3> branchRight;
static int forkStep = -1;			// where it leaves riverCentre, -1 for no fork
static glm::vec3 branchEnd(0.0f, 0.0f, 0.0f);
static float branchHeading = 0.0f;
static float branchSide = 1.0f;

// The banks
static const float bankSlopeWidth = 2.0f;	// how far the slope reaches back from the water
static const float bankHeight = 0.6f;		// how far the ground sits above the water
static const float backdropAcross = 24.0f;	// how far out the painted forest stands
static const float backdropHeight = 13.0f;	// how tall it is, kept in proportion to the distance
static const float backdropTile = 80.0f;	// metres of river per repeat of the texture

// The dunes are painted on two walls, one behind the other, so the far ridge
// shows above the near one through its cut-out sky
static const float duneNearAcross = 45.0f;
static const float duneNearHeight = 30.0f;
static const float duneNearTile = 165.0f;
static const float duneFarAcross = 90.0f;	// past the ground, but hidden behind the near wall
static const float duneFarHeight = 105.0f;
static const float duneFarTile = 360.0f;
static const float bankGroundWidth = 63.0f;	// how far the flat ground reaches back

static bool segmentFork(int index) {
	return index >= forkFirst && (index - forkFirst) % forkEvery == 0;
}

static void closeFork() {
	branchCentre.clear();
	branchRight.clear();
	forkStep = -1;
}

// Which way a segment turns
static int segmentBend(int index) {
	if (index < 2)
		return 0;			// start on a straight

	if (segmentFork(index))
		return 0;

	int h = (index * 1103515245 + 12345) >> 16 & 0x7fff;
	if (h % 10 < 3)
		return 0;
	return (index % 2 == 0) ? 1 : -1;	// bends alternate
}

// Grow one segment onto the far end of the centre line
static void appendSegment(int index) {
	float curve = segmentBend(index) * (riverStepLength / bendRadius);

	// The other way opens and grows step for step with the river, so the
	// two stay the same length and one can be swapped in for the other.
	if (branchCentre.empty() && segmentFork(index)) {
		forkStep = (int)riverCentre.size() - 1;
		branchEnd = riverEnd;
		branchHeading = riverEndHeading;
		branchSide = (index % 4 < 2) ? 1.0f : -1.0f;
	}

	for (int i = 0; i < segmentSteps; i++) {
		riverEndHeading += curve;
		glm::vec3 forward(sinf(riverEndHeading), 0.0f, -cosf(riverEndHeading));
		riverEnd += forward * riverStepLength;

		riverCentre.push_back(riverEnd);
		riverRight.push_back(glm::vec3(-forward.z, 0.0f, forward.x));

		if (forkStep < 0)
			continue;

		branchHeading += ((int)branchCentre.size() < forkSteps)
			? branchSide * (riverStepLength / forkRadius) : curve;

		glm::vec3 away(sinf(branchHeading), 0.0f, -cosf(branchHeading));
		branchEnd += away * riverStepLength;

		branchCentre.push_back(branchEnd);
		branchRight.push_back(glm::vec3(-away.z, 0.0f, away.x));
	}
}

static void buildCentreLine() {
	// the line starts behind the boat, which sits at the origin
	riverEnd = glm::vec3(0.0f, 0.0f, segmentsBehind * segmentSteps * riverStepLength);
	riverEndHeading = 0.0f;

	riverCentre.push_back(riverEnd);
	riverRight.push_back(glm::vec3(1.0f, 0.0f, 0.0f));

	for (int s = 0; s < segmentCount; s++)
		appendSegment(s);
}

static void placeBoatOnRiver() {
	int i = segmentsBehind * segmentSteps;
	glm::vec3 forward = glm::normalize(riverCentre[i + 1] - riverCentre[i]);

	boatPosition = riverCentre[i];
	boatHeading = atan2f(forward.x, -forward.z);
}

// Where a point sits on the river: x is how far along it, y is how far across
static glm::vec2 riverPlace(glm::vec3 p) {
	int best = 0;
	float bestDistance = glm::length(p - riverCentre[0]);

	for (int i = 1; i <= riverSteps; i++) {
		float d = glm::length(p - riverCentre[i]);
		if (d < bestDistance) {
			bestDistance = d;
			best = i;
		}
	}
	return glm::vec2(riverOffset + best * riverStepLength,
	glm::dot(p - riverCentre[best], riverRight[best]));
}

// and the way back, so a thing can be steered by the river
static glm::vec3 riverPoint(float along, float across)
{
	float f = (along - riverOffset) / riverStepLength;
	int i = (int)f;
	if (i < 0)
		i = 0;
	if (i > riverSteps - 1)
		i = riverSteps - 1;
	float t = f - i;

	return riverCentre[i] * (1.0f - t) + riverCentre[i + 1] * t + riverRight[i] * across;
}

// Once the boat has moved on, drop the segment behind it and grow a new one at the far end
static bool rollRiver() {
	if (riverPlace(boatPosition).x - riverOffset < segmentsBehind * segmentSteps * riverStepLength)
		return false;

	riverCentre.erase(riverCentre.begin(), riverCentre.begin() + segmentSteps);
	riverRight.erase(riverRight.begin(), riverRight.begin() + segmentSteps);

	if (!branchCentre.empty()) {
		forkStep -= segmentSteps;
		if (forkStep < 0)		// the split has gone past, river keeps its own way
			closeFork();
	}

	riverOffset += segmentSteps * riverStepLength;
	riverSegment++;
	appendSegment(riverSegment + segmentCount - 1);
	return true;
}

// Which way the boat went
static bool checkFork() {
	if (branchCentre.empty())
		return false;

	float past = riverPlace(boatPosition).x - (riverOffset + forkStep * riverStepLength);
	if (past < forkChoose)
		return false;

	float nearest = glm::length(boatPosition - branchCentre[0]);
	for (size_t i = 1; i < branchCentre.size(); i++) {
		float d = glm::length(boatPosition - branchCentre[i]);
		if (d < nearest)
			nearest = d;
	}

	if (nearest < riverHalfWidth) {
		// it took the branch, so that becomes the river from the split onwards
		riverCentre.resize(forkStep + 1);
		riverRight.resize(forkStep + 1);
		riverCentre.insert(riverCentre.end(), branchCentre.begin(), branchCentre.end());
		riverRight.insert(riverRight.end(), branchRight.begin(), branchRight.end());
		riverEnd = riverCentre.back();
		riverEndHeading = branchHeading;
	} else if (past < forkCommit) {
		return false;
	}

	closeFork();
	return true;
}

// placement of models on the river bank - where, turned and sized at random
struct Placement {
	int type;
	glm::vec3 position;
	float rotation;
	float scale;
	float lean; // how much a tree leans towards the river when it grows out of the bank slope
	glm::vec3 leanAxis;
};

// How high the ground is at a given distance across from the centre line
static float groundHeight(float across) {
	float a = fabsf(across);
	if (a <= riverHalfWidth)
		return 0.0f;
	if (a >= riverHalfWidth + bankSlopeWidth)
		return bankHeight;
	return bankHeight * (a - riverHalfWidth) / bankSlopeWidth;
}


static GLuint LoadTextureTileBox(const char *texture_file_path)
{
	int w, h, channels;
	uint8_t* img = stbi_load(texture_file_path, &w, &h, &channels, 4);
	GLuint texture;
	// Generate an OpenGl texture and make use of it
	glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_2D, texture);

	// set wrapping to repeat
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

	if (img)
	{
		// Load the image into the current OpenGl texture
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
		glGenerateMipmap(GL_TEXTURE_2D);
	} else
	{
		std::cout << "Failed to load texture" << texture_file_path << std::endl;
	}
	stbi_image_free(img);

	return texture;
}

struct Skybox
{
	GLfloat vertex_buffer_data[72] = {
		// Front (+Z)
		-1.0f, -1.0f, 1.0f,
		1.0f, -1.0f, 1.0f,
		1.0f, 1.0f, 1.0f,
		-1.0f, 1.0f, 1.0f,

		// Back (-Z)
		1.0f, -1.0f, -1.0f,
		-1.0f, -1.0f, -1.0f,
		-1.0f, 1.0f, -1.0f,
		1.0f, 1.0f, -1.0f,

		// Left (-X)
		-1.0f, -1.0f, -1.0f,
		-1.0f, -1.0f, 1.0f,
		-1.0f, 1.0f, 1.0f,
		-1.0f, 1.0f, -1.0f,

		// Right (+X)
		1.0f, -1.0f, 1.0f,
		1.0f, -1.0f, -1.0f,
		1.0f, 1.0f, -1.0f,
		1.0f, 1.0f, 1.0f,

		// Top (+Y)
		-1.0f, 1.0f, 1.0f,
		1.0f, 1.0f, 1.0f,
		1.0f, 1.0f, -1.0f,
		-1.0f, 1.0f, -1.0f,

		// Bottom (-Y)
		-1.0f, -1.0f, -1.0f,
		1.0f, -1.0f, -1.0f,
		1.0f, -1.0f, 1.0f,
		-1.0f, -1.0f, 1.0f,
	};

	GLuint index_buffer_data[36] = {
		0, 2, 1,
		0, 3, 2,
		4, 6, 5,
		4, 7, 6,
		8, 10, 9,
		8, 11, 10,
		12, 14, 13,
		12, 15, 14,
		16, 18, 17,
		16, 19, 18,
		20, 22, 21,
		20, 23, 22,
	};

	GLfloat uv_buffer_data[48] = {
		// Front (+Z): middle row, 2nd cell
		0.5f, 2.0f/3,
		0.25f, 2.0f/3,
		0.25f, 1.0f/3,
		0.5f, 1.0f/3,

		// Back (-Z): middle row, 4th cell
		1.0f, 2.0f/3,
		0.75f, 2.0f/3,
		0.75f, 1.0f/3,
		1.0f, 1.0f/3,

		// Left (-X): middle row, 3rd cell
		0.75f, 2.0f/3,
		0.5f, 2.0f/3,
		0.5f, 1.0f/3,
		0.75f, 1.0f/3,

		// Right (+X): middle row, 1st cell
		0.25f, 2.0f/3,
		0.0f, 2.0f/3,
		0.0f, 1.0f/3,
		0.25f, 1.0f/3,

		// Top (+Y): top row, 2nd cell
		0.5f, 1.0f/3,
		0.25f, 1.0f/3,
		0.25f, 0.0f,
		0.5f, 0.0f,

		// Bottom (-Y): bottom row, 2nd cell
		0.5f, 1.0f,
		0.25f, 1.0f,
		0.25f, 2.0f/3,
		0.5f, 2.0f/3,
	};

	GLuint vertexArrayID;
	GLuint vertexBufferID;
	GLuint indexBufferID;
	GLuint textureID;
	GLuint uvBufferID;

	GLuint mvpMatrixID;
	GLuint textureSamplerID;
	GLuint programID;

	void initialize() {
		glGenVertexArrays(1, &vertexArrayID);
		glBindVertexArray(vertexArrayID);

		glGenBuffers(1, &vertexBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
		glBufferData(GL_ARRAY_BUFFER, sizeof(vertex_buffer_data), vertex_buffer_data, GL_STATIC_DRAW);

		glGenBuffers(1, &uvBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
		glBufferData(GL_ARRAY_BUFFER, sizeof(uv_buffer_data), uv_buffer_data, GL_STATIC_DRAW);

		glGenBuffers(1, &indexBufferID);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(index_buffer_data), index_buffer_data, GL_STATIC_DRAW);

		programID = LoadShadersFromFile("../river_cruise/shader/sky.vert", "../river_cruise/shader/sky.frag");
		if (programID == 0)
			{
					std::cerr << "Failed to load shaders." << std::endl;
				}
		mvpMatrixID = glGetUniformLocation(programID, "MVP");
		textureSamplerID = glGetUniformLocation(programID, "textureSampler");

		// Load the sky texture, then change its settings so that no seams appear
		textureID = LoadTextureTileBox("../river_cruise/texture/sky.png");
		glBindTexture(GL_TEXTURE_2D, textureID);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	}

	void render(glm::mat4 cameraMatrix, glm::vec3 cameraPosition) {
		glUseProgram(programID);
		glBindVertexArray(vertexArrayID);

		// The sky must never hide the scene, so do not write to the depth buffer
		glDepthMask(GL_FALSE);

		glEnableVertexAttribArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);

		glEnableVertexAttribArray(2);
		glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
		glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, 0);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);

		// Keep the cube centred on the camera
		glm::mat4 modelMatrix = glm::translate(glm::mat4(1.0f), cameraPosition);
		modelMatrix = glm::scale(modelMatrix, glm::vec3(zFar * 0.5f));
		glm::mat4 mvp = cameraMatrix * modelMatrix;
		glUniformMatrix4fv(mvpMatrixID, 1, GL_FALSE, &mvp[0][0]);

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, textureID);
		glUniform1i(textureSamplerID, 0);

		glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_INT, (void*)0);

		glDisableVertexAttribArray(0);
		glDisableVertexAttribArray(2);
		glDepthMask(GL_TRUE);
	}

	void cleanup() {
			glDeleteBuffers(1, &vertexBufferID);
			glDeleteBuffers(1, &indexBufferID);
			glDeleteBuffers(1, &uvBufferID);
			glDeleteTextures(1, &textureID);
			glDeleteVertexArrays(1, &vertexArrayID);
			glDeleteProgram(programID);
		}
};

struct Model {
	// Shader variable IDs
	GLuint mvpMatrixID;
	GLuint modelMatrixID;
	GLuint lightPositionID;
	GLuint lightIntensityID;
	GLuint lightMatrixID;
	GLuint shadowMapID;
	GLuint uvScrollID;
	GLuint shadowedID;
	GLuint glossyID;
	GLuint hazeRangeID;
	GLuint hazeColourID;
	GLuint textureSamplerID;
	GLuint textureID;
	GLuint programID;
	GLuint skinnedID;
	GLuint jointMatricesID;

	// true for a model whose own normals we throw away in favour of flat ones
	bool flatNormals = false;

	tinygltf::Model model;

	// Each VAO corresponds to each mesh primitive in the GLTF model
	struct PrimitiveObject {
		GLuint vao;
		std::map<int, GLuint> vbos;
	};
	std::vector<PrimitiveObject> primitiveObjects;

	GLuint normalBufferID;

	bool loadModel(tinygltf::Model &model, const char *filename) {
		tinygltf::TinyGLTF loader;
		std::string err;
		std::string warn;

		bool res = loader.LoadASCIIFromFile(&model, &err, &warn, filename);
		if (!warn.empty()) {
			std::cout << "WARN: " << warn << std::endl;
		}

		if (!err.empty()) {
			std::cout << "ERR: " << err << std::endl;
		}

		if (!res)
			std::cout << "Failed to load glTF: " << filename << std::endl;
		else
			std::cout << "Loaded glTF: " << filename << std::endl;

		return res;
	}

	// Skinning
	struct SkinObject {
		std::vector<glm::mat4> inverseBindMatrices;
		std::vector<glm::mat4> globalJointTransforms;
		std::vector<glm::mat4> jointMatrices;
	};
	struct SamplerObject {
		std::vector<float> input;
		std::vector<glm::vec4> output;
		int interpolation;
	};
	struct AnimationObject {
		std::vector<SamplerObject> samplers;
	};
	std::vector<SkinObject> skinObjects;
	std::vector<AnimationObject> animationObjects;

	glm::mat4 getNodeTransform(const tinygltf::Node &node) {
		glm::mat4 transform(1.0f);

		if (node.matrix.size() == 16) {
			transform = glm::make_mat4(node.matrix.data());
		} else {
			if (node.translation.size() == 3) {
				transform = glm::translate(transform, glm::vec3(node.translation[0], node.translation[1], node.translation[2]));
			}
			if (node.rotation.size() == 4) {
				glm::quat q(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]);
				transform *= glm::mat4_cast(q);
			}
			if (node.scale.size() == 3) {
				transform = glm::scale(transform, glm::vec3(node.scale[0], node.scale[1], node.scale[2]));
			}
		}
		return transform;
	}

	void computeLocalNodeTransform(const tinygltf::Model &model, int nodeIndex,
		std::vector<glm::mat4> &localTransforms) {
		const tinygltf::Node &node = model.nodes[nodeIndex];
		localTransforms[nodeIndex] = getNodeTransform(node);

		for (size_t i = 0; i < node.children.size(); i++)
			computeLocalNodeTransform(model, node.children[i], localTransforms);
	}

	void computeGlobalNodeTransform(const tinygltf::Model &model,
		const std::vector<glm::mat4> &localTransforms, int nodeIndex,
		const glm::mat4 &parentTransform, std::vector<glm::mat4> &globalTransforms) {
		globalTransforms[nodeIndex] = parentTransform * localTransforms[nodeIndex];

		const tinygltf::Node &node = model.nodes[nodeIndex];
		for (size_t i = 0; i < node.children.size(); i++)
			computeGlobalNodeTransform(model, localTransforms, node.children[i], globalTransforms[nodeIndex], globalTransforms);
	}

	void prepareSkinning(const tinygltf::Model &model) {
		for (size_t i = 0; i < model.skins.size(); i++) {
			SkinObject skinObject;
			const tinygltf::Skin &skin = model.skins[i];

			const tinygltf::Accessor &accessor = model.accessors[skin.inverseBindMatrices];
			const tinygltf::BufferView &bufferView = model.bufferViews[accessor.bufferView];
			const tinygltf::Buffer &buffer = model.buffers[bufferView.buffer];
			const float *ptr = reinterpret_cast<const float *>(
				buffer.data.data() + accessor.byteOffset + bufferView.byteOffset);

			skinObject.inverseBindMatrices.resize(accessor.count);
			for (size_t j = 0; j < accessor.count; j++)
				skinObject.inverseBindMatrices[j] = glm::make_mat4(ptr + j * 16);

			skinObject.globalJointTransforms.resize(model.nodes.size());
			skinObject.jointMatrices.resize(skin.joints.size());

			std::vector<glm::mat4> localNodeTransforms(model.nodes.size(), glm::mat4(1.0f));
			computeLocalNodeTransform(model, skin.joints[0], localNodeTransforms);
			computeGlobalNodeTransform(model, localNodeTransforms, skin.joints[0], glm::mat4(1.0f), skinObject.globalJointTransforms);

			for (size_t j = 0; j < skin.joints.size(); j++)
				skinObject.jointMatrices[j] = skinObject.globalJointTransforms[skin.joints[j]] * skinObject.inverseBindMatrices[j];

			skinObjects.push_back(skinObject);
		}
	}

	int findKeyframeIndex(const std::vector<float> &times, float animationTime) {
		int left = 0;
		int right = (int)times.size() - 1;

		while (left <= right) {
			int mid = (left + right) / 2;

			if (mid + 1 < (int)times.size() && times[mid] <= animationTime && animationTime < times[mid + 1])
				return mid;
			else if (times[mid] > animationTime)
				right = mid - 1;
			else
				left = mid + 1;
		}
		return (int)times.size() - 2;
	}

	void prepareAnimation(const tinygltf::Model &model) {
		for (size_t a = 0; a < model.animations.size(); a++) {
			AnimationObject animationObject;

			for (size_t s = 0; s < model.animations[a].samplers.size(); s++) {
				const tinygltf::AnimationSampler &sampler = model.animations[a].samplers[s];
				SamplerObject samplerObject;

				const tinygltf::Accessor &inputAccessor = model.accessors[sampler.input];
				const tinygltf::BufferView &inputBufferView = model.bufferViews[inputAccessor.bufferView];
				const tinygltf::Buffer &inputBuffer = model.buffers[inputBufferView.buffer];

				const unsigned char *inputPtr = &inputBuffer.data[inputBufferView.byteOffset + inputAccessor.byteOffset];
				int stride = inputAccessor.ByteStride(inputBufferView);

				samplerObject.input.resize(inputAccessor.count);
				for (size_t i = 0; i < inputAccessor.count; i++)
					samplerObject.input[i] = *reinterpret_cast<const float *>(inputPtr + i * stride);

				animationObject.samplers.push_back(samplerObject);
			}
			animationObjects.push_back(animationObject);
		}
	}

	void updateAnimation(const tinygltf::Model &model, const tinygltf::Animation &anim,
		const AnimationObject &animationObject, float time, std::vector<glm::mat4> &nodeTransforms) {
		std::vector<glm::vec3> translation(model.nodes.size(), glm::vec3(0.0f));
		std::vector<glm::quat> rotation(model.nodes.size(), glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
		std::vector<glm::vec3> scale(model.nodes.size(), glm::vec3(1.0f));
		std::vector<bool> driven(model.nodes.size(), false);

		for (size_t n = 0; n < model.nodes.size(); n++) {
			const tinygltf::Node &node = model.nodes[n];
			if (node.translation.size() == 3)
				translation[n] = glm::vec3(node.translation[0], node.translation[1], node.translation[2]);
			if (node.rotation.size() == 4)
				rotation[n] = glm::quat((float)node.rotation[3], (float)node.rotation[0],
					(float)node.rotation[1], (float)node.rotation[2]);
			if (node.scale.size() == 3)
				scale[n] = glm::vec3(node.scale[0], node.scale[1], node.scale[2]);
		}

		// One clock for whole clip
		float duration = 0.0f;
		for (size_t s = 0; s < animationObject.samplers.size(); s++)
			if (!animationObject.samplers[s].input.empty()
				&& animationObject.samplers[s].input.back() > duration)
				duration = animationObject.samplers[s].input.back();

		float animationTime = duration > 0.0f ? fmod(time, duration) : 0.0f;

		for (size_t c = 0; c < anim.channels.size(); c++) {
			const tinygltf::AnimationChannel &channel = anim.channels[c];
			const tinygltf::AnimationSampler &sampler = anim.samplers[channel.sampler];

			const tinygltf::Accessor &outputAccessor = model.accessors[sampler.output];
			const tinygltf::BufferView &outputBufferView = model.bufferViews[outputAccessor.bufferView];
			const tinygltf::Buffer &outputBuffer = model.buffers[outputBufferView.buffer];

			const std::vector<float> &times = animationObject.samplers[channel.sampler].input;
			int keyframeIndex = 0;
			int nextIndex = 0;
			float t = 0.0f;

			if (animationTime >= times.back()) {
				keyframeIndex = nextIndex = (int)times.size() - 1;
			} else if (animationTime > times.front()) {
				keyframeIndex = findKeyframeIndex(times, animationTime);
				nextIndex = keyframeIndex + 1;
				t = (animationTime - times[keyframeIndex]) / (times[nextIndex] - times[keyframeIndex]);
				if (t < 0.0f) t = 0.0f;
			}

			const unsigned char *outputPtr = &outputBuffer.data[outputBufferView.byteOffset + outputAccessor.byteOffset];
			driven[channel.target_node] = true;
			
			if (channel.target_path == "translation") {
				glm::vec3 translation0, translation1;
				memcpy(&translation0, outputPtr + keyframeIndex * 3 * sizeof(float), 3 * sizeof(float));
				memcpy(&translation1, outputPtr + nextIndex * 3 * sizeof(float), 3 * sizeof(float));

				translation[channel.target_node] = translation0 + t * (translation1 - translation0);

			} else if (channel.target_path == "rotation") {
				glm::quat rotation0, rotation1;
				memcpy(&rotation0, outputPtr + keyframeIndex * 4 * sizeof(float), 4 * sizeof(float));
				memcpy(&rotation1, outputPtr + nextIndex * 4 * sizeof(float), 4 * sizeof(float));

				rotation[channel.target_node] = glm::slerp(rotation0, rotation1, t);

			} else if (channel.target_path == "scale") {
				glm::vec3 scale0, scale1;
				memcpy(&scale0, outputPtr + keyframeIndex * 3 * sizeof(float), 3 * sizeof(float));
				memcpy(&scale1, outputPtr + nextIndex * 3 * sizeof(float), 3 * sizeof(float));

				scale[channel.target_node] = scale0 + t * (scale1 - scale0);
			}

			for (size_t n = 0; n < model.nodes.size(); n++)
				if (driven[n])
					nodeTransforms[n] = glm::translate(glm::mat4(1.0f), translation[n])
						* glm::mat4_cast(rotation[n])
						* glm::scale(glm::mat4(1.0f), scale[n]);
		}
	}

	void updateSkinning(const std::vector<glm::mat4> &nodeTransforms) {
		const tinygltf::Skin &skin = model.skins[0];
		SkinObject &skinObject = skinObjects[0];

		computeGlobalNodeTransform(model, nodeTransforms, skin.joints[0], glm::mat4(1.0f), skinObject.globalJointTransforms);

		for (size_t i = 0; i < skin.joints.size(); i++)
			skinObject.jointMatrices[i] = skinObject.globalJointTransforms[skin.joints[i]] * skinObject.inverseBindMatrices[i];
	}

	void update(float time, int animation = 0) {
		if (model.skins.empty() || model.animations.empty())
			return;
		if (animation < 0 || animation >= (int)model.animations.size())
			animation = 0;

		std::vector<glm::mat4> nodeTransforms(model.nodes.size(), glm::mat4(1.0f));
		computeLocalNodeTransform(model, model.skins[0].joints[0], nodeTransforms);

		updateAnimation(model, model.animations[animation], animationObjects[animation], time, nodeTransforms);
		updateSkinning(nodeTransforms);
	}

	void initialize(const char *filename) {
		if (!loadModel(model, filename)) {
			return;
		}

		// Prepare buffers for rendering
		primitiveObjects = bindModel(model);

		// model with skeleton also needs its joints and its keyframes
		prepareSkinning(model);
		prepareAnimation(model);

		// Create and compile our GLSL program from the shaders
		programID = LoadShadersFromFile("../river_cruise/shader/scene.vert", "../river_cruise/shader/scene.frag");
		if (programID == 0)
		{
			std::cerr << "Failed to load shaders." << std::endl;
		}

		// Get a handle for GLSL variables
		mvpMatrixID = glGetUniformLocation(programID, "MVP");
		modelMatrixID = glGetUniformLocation(programID, "M");
		textureSamplerID = glGetUniformLocation(programID, "textureSampler");
		lightPositionID = glGetUniformLocation(programID, "lightPosition");
		lightIntensityID = glGetUniformLocation(programID, "lightIntensity");
		uvScrollID = glGetUniformLocation(programID, "uvScroll");
		shadowedID = glGetUniformLocation(programID, "shadowed");
		glossyID = glGetUniformLocation(programID, "glossy");
		hazeRangeID = glGetUniformLocation(programID, "hazeRange");
		hazeColourID = glGetUniformLocation(programID, "hazeColour");
		lightMatrixID = glGetUniformLocation(programID, "lightVP");
		shadowMapID = glGetUniformLocation(programID, "shadowMap");
		skinnedID = glGetUniformLocation(programID, "skinned");
		jointMatricesID = glGetUniformLocation(programID, "jointMatrices");
	}

	void bindMesh(std::vector<PrimitiveObject> &primitiveObjects,
				tinygltf::Model &model, tinygltf::Mesh &mesh) {

		std::map<int, GLuint> vbos;
		for (size_t i = 0; i < model.bufferViews.size(); ++i) {
			const tinygltf::BufferView &bufferView = model.bufferViews[i];

			int target = bufferView.target;

			if (bufferView.target == 0) {
				continue;
			}

			const tinygltf::Buffer &buffer = model.buffers[bufferView.buffer];
			GLuint vbo;
			glGenBuffers(1, &vbo);
			glBindBuffer(target, vbo);
			glBufferData(target, bufferView.byteLength,
						&buffer.data.at(0) + bufferView.byteOffset, GL_STATIC_DRAW);

			vbos[i] = vbo;
		}

		// Each mesh can contain several primitives (or parts), each we need to
		// bind to an OpenGL vertex array object
		//std::cout << "Mesh primitives: " << mesh.primitives.size() << std::endl;
		for (size_t i = 0; i < mesh.primitives.size(); ++i) {

			tinygltf::Primitive primitive = mesh.primitives[i];
			tinygltf::Accessor indexAccessor = model.accessors[primitive.indices];

			GLuint vao;
			glGenVertexArrays(1, &vao);
			glBindVertexArray(vao);

			for (auto &attrib : primitive.attributes) {
				tinygltf::Accessor accessor = model.accessors[attrib.second];
				int byteStride =
					accessor.ByteStride(model.bufferViews[accessor.bufferView]);
				glBindBuffer(GL_ARRAY_BUFFER, vbos[accessor.bufferView]);

				int size = 1;
				if (accessor.type != TINYGLTF_TYPE_SCALAR) {
					size = accessor.type;
				}

				// TODO: Remember to set the vaa index according to
				// the buffer in the vertex shader.
				int vaa = -1;
				std::cout << "Attrib: " << attrib.first << std::endl;
				if (attrib.first.compare("POSITION") == 0) vaa = 0;
				if (attrib.first.compare("TEXCOORD_0") == 0) vaa = 1;
				if (attrib.first.compare("NORMAL") == 0 && !flatNormals) vaa = 2;
				if (attrib.first.compare("JOINTS_0") == 0) vaa = 3;
				if (attrib.first.compare("WEIGHTS_0") == 0) vaa = 4;

				if (vaa > -1) {
					glEnableVertexAttribArray(vaa);
					glVertexAttribPointer(vaa, size, accessor.componentType,
										accessor.normalized ? GL_TRUE : GL_FALSE,
										byteStride, BUFFER_OFFSET(accessor.byteOffset));
				} else {
					std::cout << "vaa missing: " << attrib.first << std::endl;
				}
			}

			if (flatNormals) {
				// autogen normals for tree, find tree vertex positions in gltf file data
				const tinygltf::Accessor &posAccessor = model.accessors[primitive.attributes["POSITION"]];
				const tinygltf::BufferView &posView = model.bufferViews[posAccessor.bufferView];
				const tinygltf::Buffer &posBuffer = model.buffers[posView.buffer];
				const GLfloat *vertex_buffer_data = (const GLfloat *)(&posBuffer.data.at(0) + posView.byteOffset + posAccessor.byteOffset);

				std::vector<GLfloat> normal_buffer_data(posAccessor.count * 3);
				for (size_t f = 0; f < posAccessor.count / 3; ++f) {      // one face per triangle
					size_t s = 3 * f;                                       // first corner of this triangle
					glm::vec3 v0(vertex_buffer_data[3*s], vertex_buffer_data[3*s+1], vertex_buffer_data[3*s+2]);
					glm::vec3 v1(vertex_buffer_data[3*(s+1)], vertex_buffer_data[3*(s+1)+1], vertex_buffer_data[3*(s+1)+2]);
					glm::vec3 v2(vertex_buffer_data[3*(s+2)], vertex_buffer_data[3*(s+2)+1], vertex_buffer_data[3*(s+2)+2]);
					glm::vec3 n = glm::normalize(glm::cross(v1 - v0, v2 - v0));
					for (int k = 0; k < 3; ++k) {
						normal_buffer_data[3*(s+k)] = n.x;
						normal_buffer_data[3*(s+k) + 1] = n.y;
						normal_buffer_data[3*(s+k) + 2] = n.z;
					}
				}

				// Create a vertex buffer object to store the vertex normals
				glGenBuffers(1, &normalBufferID);
				glBindBuffer(GL_ARRAY_BUFFER, normalBufferID);
				glBufferData(GL_ARRAY_BUFFER, normal_buffer_data.size() * sizeof(GLfloat), normal_buffer_data.data(), GL_STATIC_DRAW);
				glEnableVertexAttribArray(2);
				glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, 0);
			}

			// Texture mapping
			if (model.textures.size() > 0) {
				tinygltf::Texture &tex = model.textures[0];

				if (tex.source > -1) {
					// Load image from file
					tinygltf::Image &image = model.images[tex.source];

					GLuint texid;
					glGenTextures(1, &texid);
					glBindTexture(GL_TEXTURE_2D, texid);

					glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

					GLenum format = GL_RGBA;
					if (image.component == 1) {
						format = GL_RED;
					} else if (image.component == 2) {
						format = GL_RG;
					} else if (image.component == 3) {
						format = GL_RGB;
					} else {
						// Unsupported format
					}

					GLenum type = GL_UNSIGNED_BYTE;
					if (image.bits == 8) {
						// As is GL_UNSIGNED_BYTE
					} else if (image.bits == 16) {
						type = GL_UNSIGNED_SHORT;
					} else {
						// Unsupported type
					}

					// Load image to OpenGL texture buffer
					glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width, image.height, 0, format, type, &image.image.at(0));

					// keep texture id for rendering
					textureID = texid;
					// Mipmapping
					glGenerateMipmap(GL_TEXTURE_2D);

				}
			}

			// Record VAO for later use
			PrimitiveObject primitiveObject;
			primitiveObject.vao = vao;
			primitiveObject.vbos = vbos;
			primitiveObjects.push_back(primitiveObject);

			glBindVertexArray(0);
		}
	}

	void bindModelNodes(std::vector<PrimitiveObject> &primitiveObjects,
						tinygltf::Model &model,
						tinygltf::Node &node) {
		// Bind buffers for the current mesh at the node
		if ((node.mesh >= 0) && (node.mesh < model.meshes.size())) {
			bindMesh(primitiveObjects, model, model.meshes[node.mesh]);
		}

		// Recursive into children nodes
		for (size_t i = 0; i < node.children.size(); i++) {
			assert((node.children[i] >= 0) && (node.children[i] < model.nodes.size()));
			bindModelNodes(primitiveObjects, model, model.nodes[node.children[i]]);
		}
	}

	std::vector<PrimitiveObject> bindModel(tinygltf::Model &model) {
		std::vector<PrimitiveObject> primitiveObjects;

		const tinygltf::Scene &scene = model.scenes[model.defaultScene];
		for (size_t i = 0; i < scene.nodes.size(); ++i) {
			assert((scene.nodes[i] >= 0) && (scene.nodes[i] < model.nodes.size()));
			bindModelNodes(primitiveObjects, model, model.nodes[scene.nodes[i]]);
		}

		return primitiveObjects;
	}

	void drawMesh(const std::vector<PrimitiveObject> &primitiveObjects,
				tinygltf::Model &model, tinygltf::Mesh &mesh) {

		for (size_t i = 0; i < mesh.primitives.size(); ++i)
		{
			GLuint vao = primitiveObjects[i].vao;
			std::map<int, GLuint> vbos = primitiveObjects[i].vbos;

			glBindVertexArray(vao);

			tinygltf::Primitive primitive = mesh.primitives[i];
			tinygltf::Accessor indexAccessor = model.accessors[primitive.indices];

			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vbos.at(indexAccessor.bufferView));

			glDrawElements(primitive.mode, indexAccessor.count,
						indexAccessor.componentType,
						BUFFER_OFFSET(indexAccessor.byteOffset));

			glBindVertexArray(0);
		}
	}

	void drawModelNodes(const std::vector<PrimitiveObject>& primitiveObjects,
						tinygltf::Model &model, tinygltf::Node &node) {
		// Draw the mesh at the node, and recursively do so for children nodes
		if ((node.mesh >= 0) && (node.mesh < model.meshes.size())) {
			drawMesh(primitiveObjects, model, model.meshes[node.mesh]);
		}
		for (size_t i = 0; i < node.children.size(); i++) {
			drawModelNodes(primitiveObjects, model, model.nodes[node.children[i]]);
		}
	}
	void drawModel(const std::vector<PrimitiveObject>& primitiveObjects,
				tinygltf::Model &model) {
		// Draw all nodes
		const tinygltf::Scene &scene = model.scenes[model.defaultScene];
		for (size_t i = 0; i < scene.nodes.size(); ++i) {
			drawModelNodes(primitiveObjects, model, model.nodes[scene.nodes[i]]);
		}
	}


	void render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix) {
		glUseProgram(programID);

		glm::mat4 mvp = cameraMatrix * modelMatrix;
		glUniformMatrix4fv(mvpMatrixID, 1, GL_FALSE, &mvp[0][0]);
		glUniformMatrix4fv(modelMatrixID, 1, GL_FALSE, &modelMatrix[0][0]);

		glUniform3fv(lightPositionID, 1, &lightPosition[0]);
		glUniform3fv(lightIntensityID, 1, &lightIntensity[0]);

		// Only the water slides its texture
		glUniform1f(uvScrollID, 0.0f);
		glUniform1f(shadowedID, 1.0f);
		glUniform1f(glossyID, 0.0f);
		glUniform2fv(hazeRangeID, 1, &hazeRange[0]);
		glUniform3fv(hazeColourID, 1, &hazeColour[0]);

		glUniform1f(skinnedID, skinObjects.empty() ? 0.0f : 1.0f);
		if (!skinObjects.empty())
			glUniformMatrix4fv(jointMatricesID, (GLsizei)skinObjects[0].jointMatrices.size(), GL_FALSE, &skinObjects[0].jointMatrices[0][0][0]);

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, textureID);
		glUniform1i(textureSamplerID, 0);

		// where the sun sees from, and what it saw
		glUniformMatrix4fv(lightMatrixID, 1, GL_FALSE, &lightVP[0][0]);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, depthTexture);
		glUniform1i(shadowMapID, 1);

		drawModel(primitiveObjects, model);
	}

	// Pass 1
	void renderDepth(glm::mat4 lightMatrix, glm::mat4 modelMatrix) {
		glUseProgram(depthProgramID);

		glm::mat4 depthMVP = lightMatrix * modelMatrix;
		glUniformMatrix4fv(depthMatrixID, 1, GL_FALSE, &depthMVP[0][0]);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, textureID);
		glUniform1f(depthSkinnedID, skinObjects.empty() ? 0.0f : 1.0f);
		if (!skinObjects.empty())
			glUniformMatrix4fv(depthJointMatricesID, (GLsizei)skinObjects[0].jointMatrices.size(), GL_FALSE, &skinObjects[0].jointMatrices[0][0][0]);

		drawModel(primitiveObjects, model);

		// depth program is shared
		glUniform1f(depthSkinnedID, 0.0f);
	}

	void cleanup() {
		glDeleteProgram(programID);
		glDeleteBuffers(1, &normalBufferID);
	}
};

struct Strip {
	// Anything built as a ribbon along the river's centre line - water, banks, painted backdrop
	std::vector<GLfloat> vertex_buffer_data;
	std::vector<GLfloat> uv_buffer_data;
	std::vector<GLfloat> normal_buffer_data;
	std::vector<GLuint> index_buffer_data;

	GLuint vertexArrayID;
	GLuint vertexBufferID;
	GLuint indexBufferID;
	GLuint uvBufferID;
	GLuint normalBufferID;
	GLuint textureID;

	GLuint mvpMatrixID;
	GLuint modelMatrixID;
	GLuint lightPositionID;
	GLuint lightIntensityID;
	GLuint uvScrollID;
	GLuint shadowedID;
	GLuint glossyID;
	GLuint cameraPositionID;
	GLuint hazeRangeID;
	GLuint hazeColourID;
	GLuint textureSamplerID;
	GLuint programID;
	GLuint lightMatrixID;
	GLuint shadowMapID;

	float tileLength;	// metres of river per repeat of the texture
	float uvScroll = 0.0f;	// how far the texture has slid, only for the water
	float shadowed;		// 0 for the backdrop, which takes no shadows
	float glossy;		// specular reflectance, 0 on everything but the water

	void begin(float tile) {
		vertex_buffer_data.clear();
		uv_buffer_data.clear();
		normal_buffer_data.clear();
		index_buffer_data.clear();

		tileLength = tile;
		shadowed = 1.0f;
		glossy = 0.0f;
	}

	void addLane(const std::vector<glm::vec3> &centre, const std::vector<glm::vec3> &right,
		float baseAlong, float offsetA, float heightA, float offsetB, float heightB) {
		int base = (int)(vertex_buffer_data.size() / 3);

		float dx = offsetB - offsetA;
		float dh = heightB - heightA;

		for (size_t i = 0; i < centre.size(); i++) {
			glm::vec3 c = centre[i];
			glm::vec3 r = right[i];
			float v = (baseAlong + i * riverStepLength) / tileLength;

			// Across the lane the surface runs (dx, dh), so its normal is (-dh, dx)
			glm::vec3 n = glm::normalize(r * -dh + glm::vec3(0.0f, dx, 0.0f));

			for (int j = 0; j < 2; j++) {
				float offset = (j == 0) ? offsetA : offsetB;
				float height = (j == 0) ? heightA : heightB;

				glm::vec3 p = c + r * offset + glm::vec3(0.0f, height, 0.0f);
				vertex_buffer_data.push_back(p.x);
				vertex_buffer_data.push_back(p.y);
				vertex_buffer_data.push_back(p.z);

				uv_buffer_data.push_back(offset / tileLength);
				uv_buffer_data.push_back(v);

				normal_buffer_data.push_back(n.x);
				normal_buffer_data.push_back(n.y);
				normal_buffer_data.push_back(n.z);
			}
		}

		addQuads(base, false);
	}

	// A wall standing along one bank, facing the river
	void addWall(const std::vector<glm::vec3> &centre, const std::vector<glm::vec3> &right,
	float baseAlong, float side, float across, float footHeight, float height) {
		int base = (int)(vertex_buffer_data.size() / 3);

		for (size_t i = 0; i < centre.size(); i++) {
			glm::vec3 c = centre[i];
			glm::vec3 r = right[i];
			float u = (baseAlong + i * riverStepLength) / tileLength;

			glm::vec3 foot = c + r * (side * across) + glm::vec3(0.0f, footHeight, 0.0f);

			// bottom of the wall, then the top
			for (int j = 0; j < 2; j++) {
				glm::vec3 p = foot + glm::vec3(0.0f, (j == 1) ? height : 0.0f, 0.0f);
				vertex_buffer_data.push_back(p.x);
				vertex_buffer_data.push_back(p.y);
				vertex_buffer_data.push_back(p.z);

				// the top row of the image is the skyline (v = 0)
				uv_buffer_data.push_back(u);
				uv_buffer_data.push_back((j == 1) ? 0.0f : 1.0f);

				// wall has a horizontal normal, point it at the sky instead for even lighting
				normal_buffer_data.push_back(0.0f);
				normal_buffer_data.push_back(1.0f);
				normal_buffer_data.push_back(0.0f);
			}
		}

		// The two banks face opposite ways, so their walls wind opposite ways
		addQuads(base, side < 0.0f);
	}

	// Join the pairs of vertices just added into triangles
	void addQuads(int base, bool flip) {
		for (int i = 0; i < riverSteps; i++) {
			int v0 = base + 2 * i;
			if (!flip) {
				index_buffer_data.push_back(v0);
				index_buffer_data.push_back(v0 + 1);
				index_buffer_data.push_back(v0 + 3);

				index_buffer_data.push_back(v0);
				index_buffer_data.push_back(v0 + 3);
				index_buffer_data.push_back(v0 + 2);
			} else {
				index_buffer_data.push_back(v0);
				index_buffer_data.push_back(v0 + 3);
				index_buffer_data.push_back(v0 + 1);

				index_buffer_data.push_back(v0);
				index_buffer_data.push_back(v0 + 2);
				index_buffer_data.push_back(v0 + 3);
			}
		}
	}

	void uploadGeometry() {
		glBindVertexArray(vertexArrayID);

		glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
		glBufferData(GL_ARRAY_BUFFER, vertex_buffer_data.size() * sizeof(GLfloat), vertex_buffer_data.data(), GL_STATIC_DRAW);

		glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
		glBufferData(GL_ARRAY_BUFFER, uv_buffer_data.size() * sizeof(GLfloat), uv_buffer_data.data(), GL_STATIC_DRAW);

		glBindBuffer(GL_ARRAY_BUFFER, normalBufferID);
		glBufferData(GL_ARRAY_BUFFER, normal_buffer_data.size() * sizeof(GLfloat), normal_buffer_data.data(), GL_STATIC_DRAW);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, index_buffer_data.size() * sizeof(GLuint), index_buffer_data.data(), GL_STATIC_DRAW);
	}

	void upload(const char *texturePath) {
		glGenVertexArrays(1, &vertexArrayID);
		glGenBuffers(1, &vertexBufferID);
		glGenBuffers(1, &uvBufferID);
		glGenBuffers(1, &normalBufferID);
		glGenBuffers(1, &indexBufferID);
		uploadGeometry();

		programID = LoadShadersFromFile("../river_cruise/shader/scene.vert", "../river_cruise/shader/scene.frag");
		if (programID == 0)
		{
			std::cerr << "Failed to load shaders." << std::endl;
		}

		mvpMatrixID = glGetUniformLocation(programID, "MVP");
		modelMatrixID = glGetUniformLocation(programID, "M");
		textureSamplerID = glGetUniformLocation(programID, "textureSampler");
		lightPositionID = glGetUniformLocation(programID, "lightPosition");
		lightIntensityID = glGetUniformLocation(programID, "lightIntensity");
		uvScrollID = glGetUniformLocation(programID, "uvScroll");
		shadowedID = glGetUniformLocation(programID, "shadowed");
		glossyID = glGetUniformLocation(programID, "glossy");
		cameraPositionID = glGetUniformLocation(programID, "cameraPosition");
		hazeRangeID = glGetUniformLocation(programID, "hazeRange");
		hazeColourID = glGetUniformLocation(programID, "hazeColour");
		lightMatrixID = glGetUniformLocation(programID, "lightVP");
		shadowMapID = glGetUniformLocation(programID, "shadowMap");
		textureID = LoadTextureTileBox(texturePath);
	}

	void render(glm::mat4 cameraMatrix) {
		glUseProgram(programID);
		glBindVertexArray(vertexArrayID);

		glEnableVertexAttribArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);

		glEnableVertexAttribArray(1);
		glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);

		glEnableVertexAttribArray(2);
		glBindBuffer(GL_ARRAY_BUFFER, normalBufferID);
		glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, 0);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);

		glm::mat4 modelMatrix = glm::mat4(1.0f);
		glm::mat4 mvp = cameraMatrix * modelMatrix;
		glUniformMatrix4fv(mvpMatrixID, 1, GL_FALSE, &mvp[0][0]);
		glUniformMatrix4fv(modelMatrixID, 1, GL_FALSE, &modelMatrix[0][0]);

		glUniform3fv(lightPositionID, 1, &lightPosition[0]);
		glUniform3fv(lightIntensityID, 1, &lightIntensity[0]);
		glUniform1f(uvScrollID, uvScroll);
		glUniform1f(shadowedID, shadowed);
		glUniform1f(glossyID, glossy);
		glUniform3fv(cameraPositionID, 1, &eye_center[0]);
		glUniform2fv(hazeRangeID, 1, &hazeRange[0]);
		glUniform3fv(hazeColourID, 1, &hazeColour[0]);

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, textureID);
		glUniform1i(textureSamplerID, 0);

		// where the sun sees from, and what it saw
		glUniformMatrix4fv(lightMatrixID, 1, GL_FALSE, &lightVP[0][0]);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, depthTexture);
		glUniform1i(shadowMapID, 1);

		glDrawElements(GL_TRIANGLES, (GLsizei)index_buffer_data.size(), GL_UNSIGNED_INT, (void*)0);

		glDisableVertexAttribArray(0);
		glDisableVertexAttribArray(1);
		glDisableVertexAttribArray(2);
	}

	void cleanup() {
		glDeleteBuffers(1, &vertexBufferID);
		glDeleteBuffers(1, &uvBufferID);
		glDeleteBuffers(1, &normalBufferID);
		glDeleteBuffers(1, &indexBufferID);
		glDeleteTextures(1, &textureID);
		glDeleteVertexArrays(1, &vertexArrayID);
		glDeleteProgram(programID);
	}
};

// Where one placed object stands, which way it is turned and how big it is
static glm::mat4 placementMatrix(const Placement &p) {
	glm::mat4 m = glm::translate(glm::mat4(1.0f), p.position);
	if (p.lean != 0.0f)
		m = glm::rotate(m, p.lean, p.leanAxis);
	m = glm::rotate(m, p.rotation, glm::vec3(0.0f, 1.0f, 0.0f));
	m = glm::scale(m, glm::vec3(p.scale));
	return m;
}

struct Landscape {
	// The ribbon of the river and its banks + variable ground and background
	Strip water;
	Strip bank;
	Strip branchWater;		// the other way at a fork
	Strip branchBank;

	struct Backdrop {
		Strip strip;
		const char *texture;
		float across;
		float height;
		float tile;
	};
	static const int maxBackdrops = 2;
	Backdrop wall[maxBackdrops];
	int walls = 0;		// furthest first

	void addBackdrop(const char *texture, float across, float height, float tile) {
		wall[walls].texture = texture;
		wall[walls].across = across;
		wall[walls].height = height;
		wall[walls].tile = tile;
		walls++;
	}

	void initialize(const char *groundTexture) {
		buildLanes();

		water.upload("../river_cruise/texture/water.png");
		bank.upload(groundTexture);
		branchWater.upload("../river_cruise/texture/water.png");
		branchBank.upload(groundTexture);
		for (int i = 0; i < walls; i++)
			wall[i].strip.upload(wall[i].texture);
	}

	void buildLanes() {
		float edge = riverHalfWidth;
		float top = riverHalfWidth + bankSlopeWidth;
		float out = top + bankGroundWidth;

		water.begin(textureTileLength);
		water.glossy = 0.8f;	// specular reflectance, rho_s
		water.addLane(riverCentre, riverRight, riverOffset, -edge, 0.0f, edge, 0.0f);

		// ground, slope, slope, ground
		bank.begin(textureTileLength);
		bank.addLane(riverCentre, riverRight, riverOffset, -out, bankHeight, -top, bankHeight);
		bank.addLane(riverCentre, riverRight, riverOffset, -top, bankHeight, -edge, 0.0f);
		bank.addLane(riverCentre, riverRight, riverOffset, edge, 0.0f, top, bankHeight);
		bank.addLane(riverCentre, riverRight, riverOffset, top, bankHeight, out, bankHeight);

		// The other way at a fork, on its own line. Its water sits a bit higher
		float branchAlong = riverOffset + (forkStep + 1) * riverStepLength;
		branchWater.begin(textureTileLength);
		branchBank.begin(textureTileLength);
		if (!branchCentre.empty()) {
			branchWater.glossy = water.glossy;
			branchWater.addLane(branchCentre, branchRight, branchAlong, -edge, 0.01f, edge, 0.01f);
			branchBank.addLane(branchCentre, branchRight, branchAlong, -out, bankHeight, -top, bankHeight);
			branchBank.addLane(branchCentre, branchRight, branchAlong, -top, bankHeight, -edge, 0.0f);
			branchBank.addLane(branchCentre, branchRight, branchAlong, edge, 0.0f, top, bankHeight);
			branchBank.addLane(branchCentre, branchRight, branchAlong, top, bankHeight, out, bankHeight);
		}

		for (int i = 0; i < walls; i++) {
			wall[i].strip.begin(wall[i].tile);
			// don't put shadows on a painted backdrop
			wall[i].strip.shadowed = 0.0f;
			wall[i].strip.addWall(riverCentre, riverRight, riverOffset, -1.0f, wall[i].across, bankHeight, wall[i].height);
			wall[i].strip.addWall(riverCentre, riverRight, riverOffset, 1.0f, wall[i].across, bankHeight, wall[i].height);
		}
	}

	void rebuild() {
		buildLanes();
		water.uploadGeometry();
		bank.uploadGeometry();
		branchWater.uploadGeometry();
		branchBank.uploadGeometry();
		for (int i = 0; i < walls; i++)
			wall[i].strip.uploadGeometry();
	}

	// the current carries the water downstream
	void flow(float deltaTime) {
		water.uvScroll -= flowSpeed * deltaTime;
	}

	void renderGround(glm::mat4 cameraMatrix) {
		water.render(cameraMatrix);
		bank.render(cameraMatrix);
		// the way not taken, while the fork is open
		if (!branchCentre.empty()) {
			branchWater.render(cameraMatrix);
			branchBank.render(cameraMatrix);
		}
	}

	void renderBackdrop(glm::mat4 cameraMatrix) {
		for (int i = 0; i < walls; i++)
			wall[i].strip.render(cameraMatrix);
	}

	void cleanup() {
		water.cleanup();
		bank.cleanup();
		branchWater.cleanup();
		branchBank.cleanup();
		for (int i = 0; i < walls; i++)
			wall[i].strip.cleanup();
	}
};

// jungle setting
struct Jungle {
	static const int treeTypes = 5;
	static const int bushTypes = 3;

	Landscape land;

	// A tree is a solid trunk with a card canopy on top. Type 4 is a palm, which
	// is all fronds and no trunk, so hasTrunk says which types draw a solid part
	Model treeSolid[treeTypes];
	Model treeCard[treeTypes];
	bool hasTrunk[treeTypes];
	Model bush[bushTypes];

	std::vector<Placement> trees;
	std::vector<Placement> bushes;

	// the canopy hides the far plane by itself, so no need for distance haze
	void applyAir() {
		zFar = 300.0f;
		hazeRange = glm::vec2(zFar, zFar * 2.0f);
	}

	void initialize() {
		static const char *treeSolidFile[treeTypes] = {
			"../river_cruise/model/forest_kit/tree_brown_1_trunk.gltf",
			"../river_cruise/model/forest_kit/tree_brown_2_trunk.gltf",
			"../river_cruise/model/forest_kit/tree_tan_1_trunk.gltf",
			"../river_cruise/model/forest_kit/tree_leaning_trunk.gltf",
			NULL
		};
		static const char *treeCardFile[treeTypes] = {
			"../river_cruise/model/forest_kit/tree_brown_1_leaves.gltf",
			"../river_cruise/model/forest_kit/tree_brown_2_leaves.gltf",
			"../river_cruise/model/forest_kit/tree_tan_1_leaves.gltf",
			"../river_cruise/model/forest_kit/tree_leaning_leaves.gltf",
			"../river_cruise/model/palm/palm.gltf"
		};
		static const char *bushFile[bushTypes] = {
			"../river_cruise/model/forest_kit/tree_brown_1_leaves.gltf",
			"../river_cruise/model/forest_kit/tree_brown_2_leaves.gltf",
			"../river_cruise/model/forest_kit/tree_tan_1_leaves.gltf"
		};

		land.addBackdrop("../river_cruise/texture/jungle_backdrop.png",
			backdropAcross, backdropHeight, backdropTile);
		land.initialize("../river_cruise/texture/jungle_floor.png");

		for (int t = 0; t < treeTypes; t++) {
			hasTrunk[t] = treeSolidFile[t] != NULL;
			if (hasTrunk[t])
				treeSolid[t].initialize(treeSolidFile[t]);
			treeCard[t].initialize(treeCardFile[t]);
		}
		for (int t = 0; t < bushTypes; t++)
			bush[t].initialize(bushFile[t]);

		build();
	}

	void build() {
		// The furthest the trunk reaches from its own origin, a tree is never
		// placed where part of its base would hang over the water
		static const float treeRadius[treeTypes] = { 2.60f, 3.16f, 2.99f, 7.17f, 1.58f };
		static const float bushBase[bushTypes] = { 1.29f, 1.53f, 2.27f };

				trees.clear();
		bushes.clear();

		// preserve segments for backtracking along the river
		for (int s = 0; s < segmentCount; s++) {
			srand(20261216 + (riverSegment + s) * 7919);

			for (int i = s * segmentSteps; i < (s + 1) * segmentSteps; i++) {
				for (int side = -1; side <= 1; side += 2) {
					int count = 2;
					if (rand() % 100 < 80)
						count++;

					for (int k = 0; k < count; k++) {
						Placement p;
						p.type = rand() % treeTypes;

						float f = (rand() % 100) / 100.0f;
						float g = (rand() % 100) / 100.0f;
						p.rotation = (rand() % 360) * 3.14159265f / 180.0f;
						p.scale = 0.4f + (rand() % 100) / 100.0f * 0.9f;

						float radius = treeRadius[p.type] * p.scale;
						float gg = g * g;
						float across = riverHalfWidth + radius + gg * gg * 20.0f;

						// A tree whose base is on the slope grows out over the water
						float onSlope = (riverHalfWidth + bankSlopeWidth - (across - radius)) / bankSlopeWidth;
						if (onSlope < 0.0f)
							onSlope = 0.0f;
						if (onSlope > 1.0f)
							onSlope = 1.0f;
						p.lean = onSlope * (0.10f + (rand() % 100) / 100.0f * 0.17f);
						p.leanAxis = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), riverRight[i]) * (float)(-side);

						// sink trees so they look like they're growing out of the ground
						float baseY = groundHeight(across - radius) - (0.10f + 0.15f * p.scale);

						// sink it far enough that the lifted side stays under the ground
						float lift = radius * sinf(p.lean) - (groundHeight(across + radius) - groundHeight(across - radius));
						if (lift > 0.0f)
							baseY -= lift;
						glm::vec3 c = riverCentre[i] * (1.0f - f) + riverCentre[i + 1] * f;
						p.position = c + riverRight[i] * (side * across) + glm::vec3(0.0f, baseY, 0.0f);

						trees.push_back(p);
					}

					// Bushes, close to the water
					count = 3;
					if (rand() % 100 < 50)
						count++;

					for (int k = 0; k < count; k++) {
						Placement p;
						p.type = rand() % bushTypes;

						float f = (rand() % 100) / 100.0f;
						float g = (rand() % 100) / 100.0f;
						float across = riverHalfWidth + 0.2f + g * g * 6.0f;

						p.rotation = (rand() % 360) * 3.14159265f / 180.0f;
						p.scale = 0.20f + g * 0.25f;
						p.lean = 0.0f;
						p.leanAxis = glm::vec3(0.0f, 0.0f, 1.0f);

						glm::vec3 c = riverCentre[i] * (1.0f - f) + riverCentre[i + 1] * f;
						p.position = c + riverRight[i] * (side * across);
						// Sink it so the underside of the canopy is just below the ground
						p.position.y = groundHeight(across) - bushBase[p.type] * p.scale - 0.05f;

						bushes.push_back(p);
					}
				}
			}
		}
	}

	void rebuild() {
		land.rebuild();
		build();
	}

	void flow(float deltaTime) {
		land.flow(deltaTime);
	}

	// Ground first, then the trunks, then the painted backdrop so most of it is
	// already hidden behind them, and the cards last.
	void render(glm::mat4 cameraMatrix) {
		land.renderGround(cameraMatrix);
		renderSolid(cameraMatrix, false);
		land.renderBackdrop(cameraMatrix);
		renderCards(cameraMatrix, false);
	}

	// Pass 1
	void renderDepth(glm::mat4 lightMatrix) {
		renderSolid(lightMatrix, true);
		renderCards(lightMatrix, true);
	}

	// trees.
	void renderSolid(glm::mat4 matrix, bool depth) {
		for (int t = 0; t < treeTypes; t++) {
			if (!hasTrunk[t])
				continue;
			for (size_t k = 0; k < trees.size(); k++) {
				Placement &p = trees[k];
				if (p.type != t)
					continue;
				if (glm::distance(p.position, boatPosition) > treeDrawDistance)
					continue;
				if (depth)
					treeSolid[t].renderDepth(matrix, placementMatrix(p));
				else
					treeSolid[t].render(matrix, placementMatrix(p));
			}
		}
	}

	// leaves
	void renderCards(glm::mat4 matrix, bool depth)
	{
		glDisable(GL_CULL_FACE);

		for (int t = 0; t < treeTypes; t++) {
			for (size_t k = 0; k < trees.size(); k++) {
				Placement &p = trees[k];
				if (p.type != t)
					continue;
				if (glm::distance(p.position, boatPosition) > treeDrawDistance)
					continue;
				if (depth)
					treeCard[t].renderDepth(matrix, placementMatrix(p));
				else
					treeCard[t].render(matrix, placementMatrix(p));
			}
		}
		for (int t = 0; t < bushTypes; t++) {
			for (int t = 0; t < bushTypes; t++) {
				for (size_t k = 0; k < bushes.size(); k++) {
					Placement &p = bushes[k];
					if (p.type != t)
						continue;
					if (glm::distance(p.position, boatPosition) > bushDrawDistance)
						continue;
					if (depth)
						bush[t].renderDepth(matrix, placementMatrix(p));
					else
						bush[t].render(matrix, placementMatrix(p));
				}
			}

			glEnable(GL_CULL_FACE);
		}
	}
	void cleanup() {
		land.cleanup();
		for (int t = 0; t < treeTypes; t++) {
			if (hasTrunk[t])
				treeSolid[t].cleanup();
			treeCard[t].cleanup();
		}
		for (int t = 0; t < bushTypes; t++)
			bush[t].cleanup();
	}
};

// desert scene
struct Desert
{
	Landscape land;
	Model cactus;
	Model rock;
	Model croc;
	std::vector<Placement> cacti;
	std::vector<Placement> rocks;
	std::vector<Placement> crocs;

	// distance haze to hide cut off far plane
	void applyAir() {
		zFar = 700.0f;
		hazeRange = glm::vec2(300.0f, 650.0f);
		hazeColour = glm::vec3(0.706f, 0.725f, 0.749f);
	}

	void initialize()
	{
		// furthest first, so the nearer dunes are painted over them
		land.addBackdrop("../river_cruise/texture/dunes_far.png",
			duneFarAcross, duneFarHeight, duneFarTile);
		land.addBackdrop("../river_cruise/texture/dunes_near.png",
			duneNearAcross, duneNearHeight, duneNearTile);

		land.initialize("../river_cruise/texture/sand_floor.png");
		cactus.initialize("../river_cruise/model/cactus/cactus.gltf");
		rock.initialize("../river_cruise/model/boulder/boulder.gltf");
		croc.initialize("../river_cruise/model/crocodile/crocodile.gltf");
		build();
	}

	void rebuild() {
		land.rebuild();
		build();
	}

	// Cacti stand back from the wet sand, on the flat in front of the near dunes
	void build() {
		cacti.clear();
		rocks.clear();
		crocs.clear();

		// preserve segments for backtracking along the river
		for (int s = 0; s < segmentCount; s++) {
			srand(20261219 + (riverSegment + s) * 6311);

			for (int i = s * segmentSteps; i < (s + 1) * segmentSteps; i++) {
				for (int side = -1; side <= 1; side += 2) {
					if (rand() % 100 >= cactusChance)
						continue;

					Placement p;
					p.type = 0;
					p.rotation = (rand() % 360) * 3.14159265f / 180.0f;
					p.scale = 0.5f + (rand() % 100) / 100.0f * 2.1f;

					// a cactus stands nearly straight, but not perfectly
					float tip = (rand() % 360) * 3.14159265f / 180.0f;
					p.lean = (rand() % 100) / 100.0f * 0.12f;
					p.leanAxis = glm::vec3(cosf(tip), 0.0f, sinf(tip));

					float f = (rand() % 100) / 100.0f;
					float across = riverHalfWidth + 4.0f
						+ (rand() % 100) / 100.0f * (duneNearAcross - riverHalfWidth - 8.0f);

					glm::vec3 c = riverCentre[i] * (1.0f - f) + riverCentre[i + 1] * f;
					p.position = c + riverRight[i] * (side * across);
					// bed it into the sand, deeper when it leans
					p.position.y = groundHeight(across) - 0.05f - 0.21f * p.scale * sinf(p.lean);

					cacti.push_back(p);
				}
			}
		}

		// Rocks on the sand, some with a crocodile lounging on top, and a few at water's edge
		for (int s = 0; s < segmentCount; s++) {
			srand(20261220 + (riverSegment + s) * 5171);

			for (int i = s * segmentSteps; i < (s + 1) * segmentSteps; i++) {
				for (int side = -1; side <= 1; side += 2) {
					float f = (rand() % 100) / 100.0f;
					glm::vec3 c = riverCentre[i] * (1.0f - f) + riverCentre[i + 1] * f;

					if (rand() % 100 < rockChance) {
						Placement p;
						p.type = 0;
						p.rotation = (rand() % 360) * 3.14159265f / 180.0f;
						p.scale = 0.20f + (rand() % 100) / 100.0f * 0.74f;
						p.lean = 0.0f;
						p.leanAxis = glm::vec3(0.0f, 1.0f, 0.0f);

						float across = 6.0f + (rand() % 100) / 100.0f * 24.0f;
						p.position = c + riverRight[i] * (side * across);
						p.position.y = groundHeight(across) + p.scale * 0.683f;
						rocks.push_back(p);

					} else if (rand() % 100 < crocOnSandChance) {
						Placement p;
						// about half of them are asleep
						p.type = (rand() % 100 < 50) ? crocIdleAnim : crocSleepAnim;
						// crocodile faces water
						glm::vec3 water = riverRight[i] * (float)-side;
						p.rotation = atan2f(water.x, water.z)
							+ (rand() % 120 - 60) * 3.14159265f / 180.0f;
						p.scale = 0.80f + (rand() % 100) / 100.0f * 0.30f;
						p.lean = 0.0f;
						p.leanAxis = glm::vec3(0.0f, 1.0f, 0.0f);

						// basking right at the water's edge
						float across = riverHalfWidth + 1.0f + (rand() % 100) / 100.0f * 5.0f;
						p.position = c + riverRight[i] * (side * across);
						p.position.y = groundHeight(across);
						crocs.push_back(p);
					}
				}
			}
		}
	}

	void flow(float deltaTime) {
		land.flow(deltaTime);
	}

	void render(glm::mat4 cameraMatrix) {
		land.renderGround(cameraMatrix);
		renderProps(rock, rocks, cameraMatrix, propDrawDistance, false);
		renderProps(croc, crocs, cameraMatrix, propDrawDistance, false);
		renderProps(cactus, cacti, cameraMatrix, propDrawDistance, false);
		land.renderBackdrop(cameraMatrix);
	}

	// Pass 1
	void renderDepth(glm::mat4 lightMatrix) {
		renderProps(cactus, cacti, lightMatrix, shadowExtent, true);
		renderProps(rock, rocks, lightMatrix, shadowExtent, true);
		renderProps(croc, crocs, lightMatrix, shadowExtent, true);
	}

	void renderProps(Model &model, std::vector<Placement> &items,
		glm::mat4 matrix, float reach, bool depth) {
		float time = (float)glfwGetTime();

		for (size_t k = 0; k < items.size(); k++) {
			Placement &p = items[k];
			if (glm::distance(p.position, boatPosition) > reach)
				continue;

			// An animated prop runs on a clock taken from where it stands, so a
			// row of them is never in step. Does nothing to an unskinned model.
			model.update(time + fmodf(fabsf(p.position.x), 5.0f), p.type);
			if (depth)
				model.renderDepth(matrix, placementMatrix(p));
			else
				model.render(matrix, placementMatrix(p));
		}
	}

	void cleanup() {
		land.cleanup();
		cactus.cleanup();
		rock.cleanup();
		croc.cleanup();
	}
};

static bool inDesert = false;
static bool sceneChanged = false;	// the setting was switched, so the ground must be rebuilt

struct Scenery {
	Jungle jungle;
	Desert desert;

	void initialize() {
		jungle.initialize();
		desert.initialize();
	}

	void applyAir() {
		if (inDesert)
			desert.applyAir();
		else
			jungle.applyAir();
	}

	void rebuild() {
		if (inDesert)
			desert.rebuild();
		else
			jungle.rebuild();
	}

	void flow(float deltaTime) {
		if (inDesert)
			desert.flow(deltaTime);
		else
			jungle.flow(deltaTime);
	}

	void render(glm::mat4 cameraMatrix) {
		if (inDesert)
			desert.render(cameraMatrix);
		else
			jungle.render(cameraMatrix);
	}

	void renderDepth(glm::mat4 lightMatrix) {
		if (inDesert)
			desert.renderDepth(lightMatrix);
		else
			jungle.renderDepth(lightMatrix);
	}

	void cleanup() {
		jungle.cleanup();
		desert.cleanup();
	}
};

// shark
struct Fin {
	std::vector<GLfloat> vertex_buffer_data;
	std::vector<GLfloat> uv_buffer_data;
	std::vector<GLfloat> normal_buffer_data;
	std::vector<GLuint> index_buffer_data;

	// where each piece sits in the index buffer, so the three can be drawn
	// separately, each on its own matrix
	int dorsalFirst, dorsalCount;
	int tailFirst, tailCount;
	int bodyFirst, bodyCount;
	int tailBodyFirst, tailBodyCount;

	GLuint vertexArrayID;
	GLuint vertexBufferID;
	GLuint uvBufferID;
	GLuint normalBufferID;
	GLuint indexBufferID;
	GLuint textureID;

	GLuint mvpMatrixID;
	GLuint modelMatrixID;
	GLuint lightPositionID;
	GLuint lightIntensityID;
	GLuint uvScrollID;
	GLuint shadowedID;
	GLuint glossyID;
	GLuint lightMatrixID;
	GLuint shadowMapID;
	GLuint textureSamplerID;
	GLuint programID;

	void addVertex(float px, float py, float pz, float nx, float ny, float nz, float v) {
		vertex_buffer_data.push_back(px);
		vertex_buffer_data.push_back(py);
		vertex_buffer_data.push_back(pz);
		normal_buffer_data.push_back(nx);
		normal_buffer_data.push_back(ny);
		normal_buffer_data.push_back(nz);
		uv_buffer_data.push_back(0.5f);
		uv_buffer_data.push_back(v);
	}

	void addFace(glm::vec3 a, glm::vec3 b, glm::vec3 c, float v) {
		glm::vec3 n = glm::normalize(glm::cross(b - a, c - a));
		int base = (int)vertex_buffer_data.size() / 3;
		addVertex(a.x, a.y, a.z, n.x, n.y, n.z, v);
		addVertex(b.x, b.y, b.z, n.x, n.y, n.z, v);
		addVertex(c.x, c.y, c.z, n.x, n.y, n.z, v);
		index_buffer_data.push_back(base);
		index_buffer_data.push_back(base + 1);
		index_buffer_data.push_back(base + 2);
	}

	// fin = flattened pyramid
	void addBlade(float front, float back, float tipX, float tipY, float halfWidth, float v) {
		glm::vec3 nose(front, 0.0f, 0.0f);
		glm::vec3 left(back, 0.0f, halfWidth);
		glm::vec3 right(back, 0.0f, -halfWidth);
		glm::vec3 tip(tipX, tipY, 0.0f);

		addFace(nose, right, tip, v);
		addFace(right, left, tip, v);
		addFace(left, nose, tip, v);
		addFace(nose, left, right, v);
	}

	void addBody(const GLfloat *stations, int count, float v) {
		int base = (int)vertex_buffer_data.size() / 3;
		for (int i = 0; i < count; i++) {
			addVertex(stations[2 * i], 0.0f,  stations[2 * i + 1], 0.0f, 1.0f, 0.0f, v);
			addVertex(stations[2 * i], 0.0f, -stations[2 * i + 1], 0.0f, 1.0f, 0.0f, v);
		}
		for (int i = 0; i + 1 < count; i++) {
			int a = base + 2 * i;
			index_buffer_data.push_back(a);
			index_buffer_data.push_back(a + 3);
			index_buffer_data.push_back(a + 2);
			index_buffer_data.push_back(a);
			index_buffer_data.push_back(a + 1);
			index_buffer_data.push_back(a + 3);
		}
	}

	void initialize() {
		// back half swings with the tail
		static const GLfloat bodyStations[] = {
			2.48f,  0.05f,    2.31f,  0.21f,    2.10f,  0.34f,
			1.82f,  0.49f,    1.47f,  0.57f,    1.08f,  0.68f,
			0.70f,  0.70f,    0.39f,  1.21f,    0.14f,  1.50f,
		   -0.04f,  1.65f,   -0.21f,  1.76f,   -0.38f,  1.18f,
		   -0.60f,  0.59f,   -0.84f,  0.56f,   -1.16f,  0.52f,
		   -1.57f,  0.46f,   -2.07f,  0.40f,   -2.55f,  0.32f,
		   -3.04f,  0.27f,   -3.23f,  0.24f
	   };

		// measured from the hinge, so the same angle turns both
		static const GLfloat tailStations[] = {
			0.25f,  0.28f,    0.00f,  0.24f,   -0.23f,  0.20f,
		   -0.59f,  0.12f,   -0.87f,  0.11f,   -1.07f,  0.05f,
		   -1.21f,  0.03f,   -1.28f,  0.02f
	   };

		dorsalFirst = (int)index_buffer_data.size();
		addBlade(0.00f, -1.65f, -0.99f, 1.00f, 0.13f, 0.125f);
		dorsalCount = (int)index_buffer_data.size() - dorsalFirst;

		tailFirst = (int)index_buffer_data.size();
		addBlade(0.00f, -0.76f, -1.33f, 1.02f, 0.07f, 0.125f);
		tailCount = (int)index_buffer_data.size() - tailFirst;

		bodyFirst = (int)index_buffer_data.size();
		addBody(bodyStations, 20, 0.625f);
		bodyCount = (int)index_buffer_data.size() - bodyFirst;

		tailBodyFirst = (int)index_buffer_data.size();
		addBody(tailStations, 8, 0.625f);
		tailBodyCount = (int)index_buffer_data.size() - tailBodyFirst;

		glGenVertexArrays(1, &vertexArrayID);
		glBindVertexArray(vertexArrayID);

		glGenBuffers(1, &vertexBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
		glBufferData(GL_ARRAY_BUFFER, vertex_buffer_data.size() * sizeof(GLfloat), vertex_buffer_data.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &uvBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
		glBufferData(GL_ARRAY_BUFFER, uv_buffer_data.size() * sizeof(GLfloat), uv_buffer_data.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &normalBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, normalBufferID);
		glBufferData(GL_ARRAY_BUFFER, normal_buffer_data.size() * sizeof(GLfloat), normal_buffer_data.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &indexBufferID);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, index_buffer_data.size() * sizeof(GLuint), index_buffer_data.data(), GL_STATIC_DRAW);

		programID = LoadShadersFromFile("../river_cruise/shader/scene.vert", "../river_cruise/shader/scene.frag");
		if (programID == 0)
		{
			std::cerr << "Failed to load shaders." << std::endl;
		}

		mvpMatrixID = glGetUniformLocation(programID, "MVP");
		modelMatrixID = glGetUniformLocation(programID, "M");
		textureSamplerID = glGetUniformLocation(programID, "textureSampler");
		lightPositionID = glGetUniformLocation(programID, "lightPosition");
		lightIntensityID = glGetUniformLocation(programID, "lightIntensity");
		uvScrollID = glGetUniformLocation(programID, "uvScroll");
		shadowedID = glGetUniformLocation(programID, "shadowed");
		glossyID = glGetUniformLocation(programID, "glossy");
		lightMatrixID = glGetUniformLocation(programID, "lightVP");
		shadowMapID = glGetUniformLocation(programID, "shadowMap");

		// Two texels - grey fin + dark water
		static const unsigned char texels[16] = {
			64, 70, 76, 255,
			64, 70, 76, 255,
			14, 23, 22, 255,
			46, 81, 79, 255
		};
		glGenTextures(1, &textureID);
		glBindTexture(GL_TEXTURE_2D, textureID);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	}

	void bind() {
		glBindVertexArray(vertexArrayID);

		glEnableVertexAttribArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);

		glEnableVertexAttribArray(1);
		glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);

		glEnableVertexAttribArray(2);
		glBindBuffer(GL_ARRAY_BUFFER, normalBufferID);
		glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, 0);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);
	}

	void unbind() {
		glDisableVertexAttribArray(0);
		glDisableVertexAttribArray(1);
		glDisableVertexAttribArray(2);
	}

	void drawPart(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, int first, int count) {
		glm::mat4 mvp = cameraMatrix * modelMatrix;
		glUniformMatrix4fv(mvpMatrixID, 1, GL_FALSE, &mvp[0][0]);
		glUniformMatrix4fv(modelMatrixID, 1, GL_FALSE, &modelMatrix[0][0]);
		glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, (void*)(first * sizeof(GLuint)));
	}

	void render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, glm::mat4 tailMatrix, glm::mat4 patchMatrix, glm::mat4 tailPatchMatrix, float fade) {
		glUseProgram(programID);
		bind();

		glUniform3fv(lightPositionID, 1, &lightPosition[0]);
		glUniform3fv(lightIntensityID, 1, &lightIntensity[0]);
		glUniform1f(uvScrollID, 0.0f);
		glUniform1f(shadowedID, 1.0f);
		glUniform1f(glossyID, 0.0f);	// only the water is glossy

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, textureID);
		glUniform1i(textureSamplerID, 0);

		// where the sun sees from, and what it saw
		glUniformMatrix4fv(lightMatrixID, 1, GL_FALSE, &lightVP[0][0]);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, depthTexture);
		glUniform1i(shadowMapID, 1);

		drawPart(cameraMatrix, modelMatrix, dorsalFirst, dorsalCount);
		drawPart(cameraMatrix, tailMatrix, tailFirst, tailCount);
		glUniform1f(uvScrollID, fade * 0.25f);
		drawPart(cameraMatrix, patchMatrix, bodyFirst, bodyCount);
		drawPart(cameraMatrix, tailPatchMatrix, tailBodyFirst, tailBodyCount);
		unbind();
	}

	// Only the fins cast shadows
	void renderDepth(glm::mat4 lightMatrix, glm::mat4 modelMatrix, glm::mat4 tailMatrix) {
		glUseProgram(depthProgramID);
		bind();

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, textureID);
		glUniform1i(depthSamplerID, 0);

		glm::mat4 depthMVP = lightMatrix * modelMatrix;
		glUniformMatrix4fv(depthMatrixID, 1, GL_FALSE, &depthMVP[0][0]);
		glDrawElements(GL_TRIANGLES, dorsalCount, GL_UNSIGNED_INT, (void*)(dorsalFirst * sizeof(GLuint)));

		depthMVP = lightMatrix * tailMatrix;
		glUniformMatrix4fv(depthMatrixID, 1, GL_FALSE, &depthMVP[0][0]);
		glDrawElements(GL_TRIANGLES, tailCount, GL_UNSIGNED_INT, (void*)(tailFirst * sizeof(GLuint)));

		unbind();
	}

	void cleanup() {
		glDeleteBuffers(1, &vertexBufferID);
		glDeleteBuffers(1, &uvBufferID);
		glDeleteBuffers(1, &normalBufferID);
		glDeleteBuffers(1, &indexBufferID);
		glDeleteVertexArrays(1, &vertexArrayID);
		glDeleteTextures(1, &textureID);
		glDeleteProgram(programID);
	}
};


// Which way the boat is pointing
static glm::vec3 boatForward() {
	return glm::vec3(sin(boatHeading), 0.0f, -cos(boatHeading));
}

// Row, turn, and let drag slow it down again; then keep it between the banks
static void moveBoat(float deltaTime) {
	boatHeading += boatTurnRate * deltaTime;
	boatPosition += boatForward() * boatSpeed * deltaTime;
	oarPhase += boatSpeed * deltaTime * oarStrokeRate;
	boatSpeed -= boatSpeed * drag * deltaTime;
	boatTurnRate -= boatTurnRate * turnDrag * deltaTime;

	// at a fork it is free to pick a channel until one of them wins
	if (!branchCentre.empty() && riverPlace(boatPosition).x > riverOffset + forkStep * riverStepLength)
		return;

	// keep it between the banks, measured across the river
	glm::vec2 place = riverPlace(boatPosition);
	float limit = riverHalfWidth - 1.5f;

	if (place.y > limit || place.y < -limit) {
		float target = place.y > limit ? limit : -limit;
		boatPosition += riverPoint(place.x, target) - riverPoint(place.x, place.y);
	}
}

// The boat model lies along x, so turn it to face the heading. It is lowered
// slightly so the hull sits in the water rather than on it.
static glm::mat4 boatMatrix() {
	glm::mat4 m = glm::translate(glm::mat4(1.0f), boatPosition + glm::vec3(0.0f, -0.12f, 0.0f));
	return glm::rotate(m, glm::radians(90.0f) - boatHeading, glm::vec3(0.0f, 1.0f, 0.0f));
}

// Both oars turn about their own rowlock, by one shared angle: they sweep with
// the rowing, and lean to one side as the boat turns
static glm::mat4 oarMatrix(glm::vec3 pivot, float mirror) {
	// mirror oars on forward movement
	float angle = mirror * sinf(oarPhase) * oarStrokeAngle - boatTurnRate * oarTurnAngle;
	glm::mat4 m = glm::translate(boatMatrix(), pivot);
	return glm::rotate(m, angle, glm::vec3(0.0f, 1.0f, 0.0f));
}

// The fin sets off behind the boat and off to one side, then overtakes it. follows the river center
static void startFin() {
	glm::vec2 here = riverPlace(boatPosition);

	finAlong = here.x - 20.0f;
	finAcross = here.y > 0.0f ? -finSideOffset : finSideOffset;
	finEvent.start();
}

// inside of next bend where the bank cuts line of sight
static void placeCross() {
	float base = riverPlace(boatPosition).x + crossNear;
	crossSide = 1.0f;
	crossAlong = base;

	for (float ahead = 0.0f; ahead <= 100.0f; ahead += 25.0f) {
		float along = base + ahead;
		int bend = segmentBend(riverSegment
			+ (int)((along - riverOffset) / (segmentSteps * riverStepLength)));
		if (bend != 0) {
			crossSide = (float)bend;
			crossAlong = along;
			return;
		}
	}
}

static float crossRate() {
	return scorpionSting / (crossStrike * crossDuration);
}

// frog bobs, scorpion attached to back
static glm::mat4 crossBaseMatrix() {
	float u = crossEvent.time / crossDuration;

	// riverPoint's across axis
	glm::vec3 right = riverPoint(crossAlong, 1.0f) - riverPoint(crossAlong, 0.0f);
	// off the inside bank of the bend, and across to just short of the far one
	float across = crossSide * (crossFrom + (0.8f - riverHalfWidth - crossFrom) * u);
	glm::vec3 p = riverPoint(crossAlong, across);

	// 0.519 is how far the frog's  feet sit below its origin.
	float onLand = groundHeight(across) / bankHeight;
	p.y = groundHeight(across)
		+ frogScale * (frogRide + onLand * (0.519f - frogRide))
		+ crossBob * frogScale * (1.0f - onLand) * sinf(crossEvent.time * 2.2f);

	// and goes under for good once it has been stung
	if (u > crossStrike)
		p.y -= 1.4f * frogScale * powf((u - crossStrike) / (1.0f - crossStrike), 2.0f);

	glm::mat4 m = glm::translate(glm::mat4(1.0f), p);
	return glm::rotate(m, atan2f(-crossSide * right.x, -crossSide * right.z)
		+ 0.07f * sinf(crossEvent.time * 2.2f), glm::vec3(0.0f, 1.0f, 0.0f));
}

static glm::mat4 frogMatrix() {
	return glm::scale(crossBaseMatrix(), glm::vec3(frogScale));
}

static glm::mat4 scorpionMatrix() {
	glm::mat4 m = glm::translate(crossBaseMatrix(), glm::vec3(0.0f,
		0.42f * frogScale + 0.21f * scorpionScale, -0.25f * frogScale));
	m = glm::rotate(m, 1.5707963f, glm::vec3(0.0f, 1.0f, 0.0f));
	m = glm::rotate(m, -1.5707963f, glm::vec3(1.0f, 0.0f, 0.0f));
	return glm::scale(m, glm::vec3(scorpionScale));
}

static void startCross() {
	placeCross();
	crossEvent.start();
}

static float finTailAngle() {
	return finTailSway * sinf(finTailRate * finEvent.time);
}

static glm::mat4 finBaseMatrix(float height) {
	float along = finAlong + finSpeed * finEvent.time;
	glm::vec3 p = riverPoint(along, finAcross);
	p.y = height;

	// it follows the river round, so take the heading from the line itself
	glm::vec3 step = riverPoint(along + 1.0f, finAcross) - p;
	glm::mat4 m = glm::translate(glm::mat4(1.0f), p);
	return glm::rotate(m, glm::radians(90.0f) - atan2f(step.x, -step.z), glm::vec3(0.0f, 1.0f, 0.0f));
}

static glm::mat4 finMatrix() {
	return finBaseMatrix(finRise * sinf(3.14159265f * finEvent.time / finDuration) - finBackDepth);
}

// The dark patch stays on the surface while the fin rises and sinks through it
static glm::mat4 finPatchMatrix()
{
	return finBaseMatrix(0.02f);
}

// The tail fin sits behind the dorsal and sweeps slowly from side to side
static glm::mat4 finTailMatrix() {
	glm::mat4 m = glm::translate(finMatrix(), glm::vec3(finTailOffset, finTailDrop, 0.0f));
	return glm::rotate(m, finTailAngle(), glm::vec3(0.0f, 1.0f, 0.0f));
}

static glm::mat4 finTailPatchMatrix() {
	glm::mat4 m = glm::translate(finPatchMatrix(), glm::vec3(finTailOffset, 0.01f, 0.0f));
	return glm::rotate(m, finTailAngle(), glm::vec3(0.0f, 1.0f, 0.0f));
}

// gradually fade out the body's shadow
static float finFade() {
	float t = (finEvent.time - finDuration * 0.75f) / (finDuration * 0.25f);
	return t < 0.0f ? 0.0f : t;
}

// Where bird i is at time t: it lifts out of the canopy, spirals out and up
// over the river, and keeps climbing until it is out of sight
static glm::vec3 birdPosition(int i, float t) {
	float u = t / flockDuration;
	float eased = u * u * (3.0f - 2.0f * u);	// so they do not burst out at full speed
	float peel = powf(u, 3.0f);		// they hold the circle, then all leave together

	// up out of the trees, round over the river, then away over the far bank
	float angle = flockSide * 1.5707963f + flockTurns * 2.0f * 3.14159265f * eased - i * flockSpread;

	glm::vec3 p = riverPoint(flockAlong - flockRadius * cosf(angle),flockRadius * sinf(angle)
		+ flockSide * (flockEnter * powf(1.0f - u, 3.0f) - flockAway * peel));
	p.y = flockCanopy + flockLift * (1.0f - powf(1.0f - u, 4.0f))
		+ i * 0.5f - flockSink * peel;
	return p;
}

// beak points along +z
static glm::mat4 birdMatrix(int i) {
	glm::vec3 p = birdPosition(i, flockEvent.time);
	glm::vec3 step = birdPosition(i, flockEvent.time + 0.05f) - p;

	glm::mat4 m = glm::translate(glm::mat4(1.0f), p);
	m = glm::rotate(m, atan2f(step.x, step.z), glm::vec3(0.0f, 1.0f, 0.0f));
	m = glm::rotate(m, flockBank, glm::vec3(0.0f, 0.0f, 1.0f));
	return glm::scale(m, glm::vec3(birdScale));
}

// start in the trees ahead of the boat
static void startFlock() {
	glm::vec2 here = riverPlace(boatPosition);

	// the circle is centred on the river. emerge from whichever bank has room
	flockSide = here.y > 0.0f ? -1.0f : 1.0f;
	flockAlong = here.x + flockAhead;
	flockEvent.start();
}

static float randomBetween(float low, float high) {
	return low + (rand() % 1000) / 1000.0f * (high - low);
}

// birds fly overhead at random intervals, straight path no banks
static void startFlyover() {
	flyoverCount = 2 + rand() % (flyoverMax - 1);

	float height = randomBetween(flyoverLow, flyoverHigh);
	float ahead = (height - 1.1f) / tanf(flyoverElevation);

	glm::vec3 forward = boatForward();
	glm::vec3 right(-forward.z, 0.0f, forward.x);
	float turn = randomBetween(-0.9f, 0.9f);
	glm::vec3 along = right * cosf(turn) + forward * sinf(turn);
	if (rand() % 2)
		along = -along;
	glm::vec3 across(-along.z, 0.0f, along.x);

	flyoverStep = along * flyoverSpeed;
	flyoverOffset = across * flyoverGap - along * (flyoverGap * 0.7f);
	flyoverStart = boatPosition + forward * ahead
		- along * (flyoverSpeed * flyoverDuration * 0.5f)
		+ glm::vec3(0.0f, height, 0.0f);
	flyoverEvent.start();
}

static void moveFlyover(float deltaTime) {
	if (flyoverEvent.advance(deltaTime, flyoverDuration))
		flyoverEvent.wait = randomBetween(flyoverGapMin, flyoverGapMax);

	if (!flyoverEvent.running()) {
		flyoverEvent.wait -= deltaTime;
		if (flyoverEvent.wait <= 0.0f)
			startFlyover();
	}
}

static glm::mat4 flyoverMatrix(int i) {
	glm::vec3 p = flyoverStart + flyoverStep * flyoverEvent.time + flyoverOffset * (float)i;

	glm::mat4 m = glm::translate(glm::mat4(1.0f), p);
	m = glm::rotate(m, atan2f(flyoverStep.x, flyoverStep.z), glm::vec3(0.0f, 1.0f, 0.0f));
	// half again as big, otherwise they are a few pixels at that distance
	return glm::scale(m, glm::vec3(birdScale * 1.5f));
}

// One model drawn several times
struct Flock {
	Model bird;

	void initialize() {
		bird.flatNormals = false;
		bird.initialize("../river_cruise/model/bird/bird.gltf");
	}

	void render(glm::mat4 cameraMatrix) {
		glDisable(GL_CULL_FACE);
		if (flockEvent.running())
			for (int i = 0; i < flockCount; i++) {
				bird.update(flockEvent.time + i * flockFlapOffset);
				bird.render(cameraMatrix, birdMatrix(i));
			}

		if (flyoverEvent.running())
			for (int i = 0; i < flyoverCount; i++) {
				bird.update(flyoverEvent.time + i * flockFlapOffset);
				bird.render(cameraMatrix, flyoverMatrix(i));
			}

		glEnable(GL_CULL_FACE);
	}

	void renderDepth(glm::mat4 lightMatrix) {
		glDisable(GL_CULL_FACE);
		if (flockEvent.running())
			for (int i = 0; i < flockCount; i++) {
				bird.update(flockEvent.time + i * flockFlapOffset);
				bird.renderDepth(lightMatrix, birdMatrix(i));
			}

		if (flyoverEvent.running())
			for (int i = 0; i < flyoverCount; i++) {
				bird.update(flyoverEvent.time + i * flockFlapOffset);
				bird.renderDepth(lightMatrix, flyoverMatrix(i));
			}

		glEnable(GL_CULL_FACE);
	}

	void cleanup() {
		bird.cleanup();
	}
};
// The scene is drawn into a texture for bloom + ambient occlusion
struct Screen {
	GLuint fbo;
	GLuint colour;
	GLuint depth;

	GLuint vertexArrayID;
	GLuint vertexBufferID;
	GLuint uvBufferID;
	GLuint indexBufferID;

	GLuint programID;
	GLuint colourSamplerID;
	GLuint bloomSamplerID;

	GLuint bloomFBO[2];
	GLuint bloomTexture[2];
	int bloomWidth;
	int bloomHeight;
	GLuint brightProgramID;
	GLuint blurProgramID;
	GLuint brightSceneID;
	GLuint blurSourceID;
	GLuint blurDirectionID;
	GLuint traced;
	GLuint tracedSamplerID;
	int tracedWidth;
	int tracedHeight;
	std::vector<unsigned char> tracedPixels;
	GLuint tracedDepthTexture;
	GLuint tracedDepthSamplerID;
	GLuint sceneDepthSamplerID;
	std::vector<float> tracedDepths;
	GLuint normal;
	GLuint occlusion;
	GLuint occlusionFBO;
	GLuint occlusionProgramID;
	GLuint occlusionNormalID;
	GLuint occlusionDepthID;
	GLuint occlusionViewID;
	GLuint occlusionProjectionID;
	GLuint occlusionSamplerID;

	void initialize() {
		glGenTextures(1, &colour);
		glBindTexture(GL_TEXTURE_2D, colour);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, framebufferWidth, framebufferHeight,
			0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
		// the blur reads between texels, and nothing may wrap in from the far edge
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		glGenTextures(1, &depth);
		glBindTexture(GL_TEXTURE_2D, depth);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, framebufferWidth, framebufferHeight,
			0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		glGenTextures(1, &normal);
		glBindTexture(GL_TEXTURE_2D, normal);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, framebufferWidth, framebufferHeight,
			0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colour, 0);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, normal, 0);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
		static const GLenum attachments[] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
		glDrawBuffers(2, attachments);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			std::cerr << "Screen framebuffer is not complete." << std::endl;
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		static const GLfloat quadVertices[] = {
			-1.0f, -1.0f,  1.0f, -1.0f,  1.0f, 1.0f, -1.0f, 1.0f
		};
		static const GLfloat quadUVs[] = {
			0.0f, 0.0f,  1.0f, 0.0f,  1.0f, 1.0f,  0.0f, 1.0f
		};
		static const GLuint quadIndices[] = { 0, 1, 2, 0, 2, 3 };

		glGenVertexArrays(1, &vertexArrayID);
		glBindVertexArray(vertexArrayID);

		glGenBuffers(1, &vertexBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
		glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);

		glGenBuffers(1, &uvBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
		glBufferData(GL_ARRAY_BUFFER, sizeof(quadUVs), quadUVs, GL_STATIC_DRAW);

		glGenBuffers(1, &indexBufferID);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(quadIndices), quadIndices, GL_STATIC_DRAW);

		programID = LoadShadersFromFile("../river_cruise/shader/post.vert", "../river_cruise/shader/post.frag");
		if (programID == 0)
		{
			std::cerr << "Failed to load post shaders." << std::endl;
			return;
		}
		colourSamplerID = glGetUniformLocation(programID, "sceneTexture");
		bloomSamplerID = glGetUniformLocation(programID, "bloomTexture");
		tracedSamplerID = glGetUniformLocation(programID, "tracedTexture");
		tracedDepthSamplerID = glGetUniformLocation(programID, "tracedDepth");
		sceneDepthSamplerID = glGetUniformLocation(programID, "sceneDepth");
		occlusionSamplerID = glGetUniformLocation(programID, "occlusionTexture");

		// half across and down
		bloomWidth = framebufferWidth / 2;
		bloomHeight = framebufferHeight / 2;

		glGenTextures(2, bloomTexture);
		glGenFramebuffers(2, bloomFBO);
		for (int i = 0; i < 2; i++)
		{
			glBindTexture(GL_TEXTURE_2D, bloomTexture[i]);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, bloomWidth, bloomHeight,
				0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

			glBindFramebuffer(GL_FRAMEBUFFER, bloomFBO[i]);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTexture[i], 0);
			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
				std::cerr << "Bloom framebuffer " << i << " is not complete." << std::endl;
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		// share the quad's vertex shader
		brightProgramID = LoadShadersFromFile("../river_cruise/shader/post.vert", "../river_cruise/shader/bright.frag");
		blurProgramID = LoadShadersFromFile("../river_cruise/shader/post.vert", "../river_cruise/shader/blur.frag");
		if (brightProgramID == 0 || blurProgramID == 0)
		{
			std::cerr << "Failed to load bloom shaders." << std::endl;
			return;
		}
		brightSceneID = glGetUniformLocation(brightProgramID, "sceneTexture");
		blurSourceID = glGetUniformLocation(blurProgramID, "sourceTexture");
		blurDirectionID = glGetUniformLocation(blurProgramID, "direction");


		tracedWidth = framebufferWidth / 2.5;
		tracedHeight = framebufferHeight / 2.5;
		tracedPixels.assign((size_t)tracedWidth * tracedHeight * 4, 0);
		glGenTextures(1, &traced);
		glBindTexture(GL_TEXTURE_2D, traced);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tracedWidth, tracedHeight,
			0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		tracedDepths.assign((size_t)tracedWidth * tracedHeight, 1.0f);
		glGenTextures(1, &tracedDepthTexture);
		glBindTexture(GL_TEXTURE_2D, tracedDepthTexture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, tracedWidth, tracedHeight,
			0, GL_RED, GL_FLOAT, NULL);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		glGenTextures(1, &occlusion);
		glBindTexture(GL_TEXTURE_2D, occlusion);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, framebufferWidth, framebufferHeight,
			0, GL_RED, GL_UNSIGNED_BYTE, NULL);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		glGenFramebuffers(1, &occlusionFBO);
		glBindFramebuffer(GL_FRAMEBUFFER, occlusionFBO);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, occlusion, 0);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			std::cerr << "Occlusion framebuffer is not complete." << std::endl;
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		occlusionProgramID = LoadShadersFromFile("../river_cruise/shader/post.vert", "../river_cruise/shader/occlusion.frag");
		if (occlusionProgramID == 0)
		{
			std::cerr << "Failed to load occlusion shader." << std::endl;
			return;
		}
		occlusionNormalID = glGetUniformLocation(occlusionProgramID, "normalTexture");
		occlusionDepthID = glGetUniformLocation(occlusionProgramID, "depthTexture");
		occlusionViewID = glGetUniformLocation(occlusionProgramID, "view");
		occlusionProjectionID = glGetUniformLocation(occlusionProgramID, "projection");
	}

	void bind() {
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glViewport(0, 0, framebufferWidth, framebufferHeight);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	}

	void drawQuad() {
		glBindVertexArray(vertexArrayID);

		glEnableVertexAttribArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);

		glEnableVertexAttribArray(1);
		glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);
		glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);

		glDisableVertexAttribArray(0);
		glDisableVertexAttribArray(1);

	}

	void trace(glm::mat4 view, glm::mat4 projection, const std::vector<glm::vec4> &spheres) {
		traceFrame(tracedPixels, tracedDepths, tracedWidth, tracedHeight, view, projection,
			lightPosition, lightIntensity, spheres);

		glBindTexture(GL_TEXTURE_2D, tracedDepthTexture);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, tracedWidth, tracedHeight,
			GL_RED, GL_FLOAT, &tracedDepths[0]);

		glBindTexture(GL_TEXTURE_2D, traced);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, tracedWidth, tracedHeight,
			GL_RGBA, GL_UNSIGNED_BYTE, &tracedPixels[0]);
	}

	void bloom() {
		glDisable(GL_DEPTH_TEST);
		glViewport(0, 0, bloomWidth, bloomHeight);

		glBindFramebuffer(GL_FRAMEBUFFER, bloomFBO[0]);
		glUseProgram(brightProgramID);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, colour);
		glUniform1i(brightSceneID, 0);
		drawQuad();

		for (int pass = 0; pass < 2; pass++)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, bloomFBO[1 - pass]);
			glUseProgram(blurProgramID);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, bloomTexture[pass]);
			glUniform1i(blurSourceID, 0);
			// one texel across on the first pass, one texel down on the second
			glUniform2f(blurDirectionID,
				pass == 0 ? 1.0f / bloomWidth : 0.0f,
				pass == 0 ? 0.0f : 1.0f / bloomHeight);
			drawQuad();
		}

		glEnable(GL_DEPTH_TEST);
	}

	void occlude(glm::mat4 view, glm::mat4 projection) {
		glDisable(GL_DEPTH_TEST);
		glBindFramebuffer(GL_FRAMEBUFFER, occlusionFBO);
		glViewport(0, 0, framebufferWidth, framebufferHeight);
		glUseProgram(occlusionProgramID);

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, normal);
		glUniform1i(occlusionNormalID, 0);

		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, depth);
		glUniform1i(occlusionDepthID, 1);

		glUniformMatrix4fv(occlusionViewID, 1, GL_FALSE, &view[0][0]);
		glUniformMatrix4fv(occlusionProjectionID, 1, GL_FALSE, &projection[0][0]);

		drawQuad();

		glActiveTexture(GL_TEXTURE0);
		glEnable(GL_DEPTH_TEST);
	}

	void draw() {
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glViewport(0, 0, framebufferWidth, framebufferHeight);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		glDisable(GL_DEPTH_TEST);
		glUseProgram(programID);

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, colour);
		glUniform1i(colourSamplerID, 0);

		//second blur
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, bloomTexture[0]);
		glUniform1i(bloomSamplerID, 1);

		glActiveTexture(GL_TEXTURE2);
		glBindTexture(GL_TEXTURE_2D, traced);
		glUniform1i(tracedSamplerID, 2);

		glActiveTexture(GL_TEXTURE3);
		glBindTexture(GL_TEXTURE_2D, tracedDepthTexture);
		glUniform1i(tracedDepthSamplerID, 3);

		glActiveTexture(GL_TEXTURE4);
		glBindTexture(GL_TEXTURE_2D, depth);
		glUniform1i(sceneDepthSamplerID, 4);

		glActiveTexture(GL_TEXTURE5);
		glBindTexture(GL_TEXTURE_2D, occlusion);
		glUniform1i(occlusionSamplerID, 5);

		drawQuad();

		glActiveTexture(GL_TEXTURE0);
		glEnable(GL_DEPTH_TEST);
	}

	void cleanup() {
		glDeleteTextures(1, &colour);
		glDeleteTextures(1, &depth);
		glDeleteFramebuffers(1, &fbo);
		glDeleteVertexArrays(1, &vertexArrayID);
		glDeleteBuffers(1, &vertexBufferID);
		glDeleteBuffers(1, &uvBufferID);
		glDeleteBuffers(1, &indexBufferID);
		glDeleteTextures(2, bloomTexture);
		glDeleteFramebuffers(2, bloomFBO);
		glDeleteTextures(1, &traced);
		glDeleteTextures(1, &tracedDepthTexture);
		glDeleteTextures(1, &normal);
		glDeleteTextures(1, &occlusion);
		glDeleteFramebuffers(1, &occlusionFBO);
		glDeleteProgram(occlusionProgramID);
		glDeleteProgram(brightProgramID);
		glDeleteProgram(blurProgramID);
		glDeleteProgram(programID);
	}
};

static void initializeShadowMap() {
	glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);

	glGenTextures(1, &depthTexture);
	glBindTexture(GL_TEXTURE_2D, depthTexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, shadowMapSize, shadowMapSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
	// anything off the edge of the map reads as the furthest depth, so it is lit
	float border[] = {
		1.0f, 1.0f, 1.0f, 1.0f
	};
	glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);

	glGenFramebuffers(1, &depthFBO);
	glBindFramebuffer(GL_FRAMEBUFFER, depthFBO);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTexture, 0);

	glDrawBuffer(GL_NONE);
	glReadBuffer(GL_NONE);

	glBindFramebuffer(GL_FRAMEBUFFER, 0);

	depthProgramID = LoadShadersFromFile("../river_cruise/shader/depth.vert", "../river_cruise/shader/depth.frag");
	if (depthProgramID == 0)
	{
		std::cerr << "Failed to load depth shaders." << std::endl;
	}

	depthMatrixID = glGetUniformLocation(depthProgramID, "depthMatrix");
	depthSamplerID = glGetUniformLocation(depthProgramID, "textureSampler");
	depthSkinnedID = glGetUniformLocation(depthProgramID, "skinned");
	depthJointMatricesID = glGetUniformLocation(depthProgramID, "jointMatrices");
}

int main(void)
{
	// initialise GLFW
	if (!glfwInit())
	{
		std::cerr << "Failed to initialize GLFW." << std::endl;
		return -1;
	}

	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE); // For MacOS
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

	// Open a window and create its OpenGL context
	window = glfwCreateWindow(windowWidth, windowHeight, "River Cruise", NULL, NULL);
	if (window == NULL)
	{
		std::cerr << "Failed to open a GLFW window." << std::endl;
		glfwTerminate();
		return -1;
	}
	glfwMakeContextCurrent(window);

	// Ensure we can capture the escape key being pressed below
	glfwSetInputMode(window, GLFW_STICKY_KEYS, GL_TRUE);
	glfwSetKeyCallback(window, key_callback);
	glfwSetCursorPosCallback(window, cursor_callback);
	glfwSetCursorPos(window, windowWidth / 2, windowHeight / 2);

	// Load OpenGL functions, gladLoadGL returns the loaded version, 0 on error.
	int version = gladLoadGL(glfwGetProcAddress);
	if (version == 0)
		{
		std::cerr << "Failed to initialize OpenGL context." << std::endl;
		return -1;
	}

	// Background
	glClearColor(0.2f, 0.2f, 0.25f, 0.0f);

	glEnable(GL_DEPTH_TEST);
	glEnable(GL_CULL_FACE);

	buildCentreLine();
	placeBoatOnRiver();
	initializeShadowMap();

	Screen screen;
	screen.initialize();

	Skybox sky;
	sky.initialize();

	Scenery scenery;
	scenery.initialize();

	Model boat;
	boat.initialize("../river_cruise/model/boat/boat.gltf");

	Model oarLeft, oarRight;
	oarLeft.initialize("../river_cruise/model/boat/oar_left.gltf");
	oarRight.initialize("../river_cruise/model/boat/oar_right.gltf");

	Fin fin;
	fin.initialize();

	Flock flock;
	flock.initialize();

	Model frog, scorpion;
	frog.initialize("../river_cruise/model/frog/frog.gltf");
	scorpion.initialize("../river_cruise/model/scorpion/scorpion.gltf");

	// Camera setup
	glm::mat4 viewMatrix, projectionMatrix;
	// sun's camera
	glm::mat4 lightViewMatrix, lightProjectionMatrix;
	lightProjectionMatrix = glm::ortho(-shadowExtent, shadowExtent, -shadowExtent, shadowExtent, depthNear, depthFar);

	// Time and frame rate tracking
	static double lastTime = glfwGetTime();
	float fTime = 0.0f;			// Time for measuring fps
	unsigned long frames = 0;


	// traced spheres, fixed in the world near the start
	std::vector<glm::vec4> spheres;
	float tracedAlong = riverPlace(boatPosition).x;
	const glm::vec2 placed[] = { glm::vec2(15.0f, 1.5f), glm::vec2(19.0f, 2.5f) };
	for (int i = 0; i < 2; i++)
	{
		glm::vec3 at = riverPoint(tracedAlong + placed[i].x, placed[i].y);
		spheres.push_back(glm::vec4(at.x, 0.6f, at.z, 0.6f));
	}

	// Main loop
	do
	{
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		// Update states for animation
		double currentTime = glfwGetTime();
		float deltaTime = float(currentTime - lastTime);
		lastTime = currentTime;

		moveBoat(deltaTime);
		if (rollRiver() | checkFork() | sceneChanged) {
			scenery.rebuild();
			sceneChanged = false;
		}
		finEvent.advance(deltaTime, finDuration);
		flockEvent.advance(deltaTime, flockDuration);
		crossEvent.advance(deltaTime, crossDuration);
		moveFlyover(deltaTime);
		scenery.flow(deltaTime);

		// how far this setting lets you see, and where its distance fades out
		scenery.applyAir();
		projectionMatrix = glm::perspective(glm::radians(FoV),
			(float)windowWidth / windowHeight, zNear, zFar);

		// the sun stays above the boat, so the river is lit the same wherever we are
		lightPosition = boatPosition + lightOffset;

		// the camera sits in the boat, looking ahead
		glm::vec3 forward = boatForward();
		eye_center = boatPosition + glm::vec3(0.0f, 1.5f, 0.0f) - forward * 1.0f;

		float lookHeading = boatHeading + lookYaw;
		glm::vec3 look(sinf(lookHeading) * cosf(lookPitch),
			sinf(lookPitch),
			-cosf(lookHeading) * cosf(lookPitch));
		viewMatrix = glm::lookAt(eye_center, eye_center + look, up);
		glm::mat4 vp = projectionMatrix * viewMatrix;

		// the sun looks down at the boat from its fixed offset
		lightViewMatrix = glm::lookAt(lightPosition, boatPosition, lightUp);
		lightVP = lightProjectionMatrix * lightViewMatrix;

		// pass 1
		glBindFramebuffer(GL_FRAMEBUFFER, depthFBO);
		glViewport(0, 0, shadowMapSize, shadowMapSize);
		glClear(GL_DEPTH_BUFFER_BIT);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glPolygonOffset(2.0f, 4.0f);
		scenery.renderDepth(lightVP);
		boat.renderDepth(lightVP, boatMatrix());
		oarLeft.renderDepth(lightVP, oarMatrix(oarPivotLeft, 1.0f));
		oarRight.renderDepth(lightVP, oarMatrix(oarPivotRight, -1.0f));
		if (finEvent.running())
			fin.renderDepth(lightVP, finMatrix(), finTailMatrix());
		if (crossEvent.running()) {
			frog.renderDepth(lightVP, frogMatrix());
			scorpion.update(crossEvent.time * crossRate(), 0);
			scorpion.renderDepth(lightVP, scorpionMatrix());
		}
		flock.renderDepth(lightVP);

		glDisable(GL_POLYGON_OFFSET_FILL);
		screen.bind();

		// pass 2
		sky.render(vp, eye_center);
		scenery.render(vp);
		boat.render(vp, boatMatrix());
		oarLeft.render(vp, oarMatrix(oarPivotLeft, 1.0f));
		oarRight.render(vp, oarMatrix(oarPivotRight, -1.0f));
		if (finEvent.running())
			fin.render(vp, finMatrix(), finTailMatrix(), finPatchMatrix(), finTailPatchMatrix(), finFade());
		if (crossEvent.running()) {
			frog.render(vp, frogMatrix());
			scorpion.update(crossEvent.time * crossRate(), 0);
			scorpion.render(vp, scorpionMatrix());
		}
		flock.render(vp);

		// pass 3
		screen.trace(viewMatrix, projectionMatrix, spheres);
		screen.occlude(viewMatrix, projectionMatrix);
		screen.bloom();
		screen.draw();

		// FPS tracking
		// Count number of frames over a few seconds and take average
		frames++;
		fTime += deltaTime;
		if (fTime > 2.0f)
		{
			float fps = frames / fTime;
			frames = 0;
			fTime = 0;

			std::stringstream stream;
			stream << std::fixed << std::setprecision(2) << "River Cruise | Frames per second (FPS): " << fps;
			glfwSetWindowTitle(window, stream.str().c_str());
		}

		// Swap buffers
		glfwSwapBuffers(window);
		glfwPollEvents();

	} // Check if the ESC key was pressed or the window was closed
	while (!glfwWindowShouldClose(window));

	// Clean up
	sky.cleanup();
	scenery.cleanup();
	screen.cleanup();
	boat.cleanup();
	oarLeft.cleanup();
	oarRight.cleanup();
	fin.cleanup();
	flock.cleanup();
	frog.cleanup();
	scorpion.cleanup();

	glDeleteFramebuffers(1, &depthFBO);
	glDeleteTextures(1, &depthTexture);
	glDeleteProgram(depthProgramID);

	// Close OpenGL window and terminate GLFW
	glfwTerminate();

	return 0;
}

// cursor movement steers camera
static void cursor_callback(GLFWwindow *window, double xpos, double ypos)
{
	if (xpos < 0 || xpos >= windowWidth || ypos < 0 || ypos > windowHeight)
		return;

	// Normalize to [0, 1]
	float x = xpos / windowWidth;
	float y = ypos / windowHeight;

	// To [-1, 1] and flip y up
	x = x * 2.0f - 1.0f;
	y = 1.0f - y * 2.0f;

	lookYaw = x * lookYawRange;
	lookPitch = y * lookPitchRange;
}

static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode)
{
	// one press = one pull on the oars
	if (key == GLFW_KEY_UP && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		boatSpeed += rowImpulse;
		if (boatSpeed > maxSpeed)
			boatSpeed = maxSpeed;
	}

	if (key == GLFW_KEY_DOWN && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		boatSpeed -= rowImpulse;
		if (boatSpeed < -0.5f * maxSpeed)
			boatSpeed = -0.5f * maxSpeed;
	}

	if (key == GLFW_KEY_LEFT && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		boatTurnRate -= turnImpulse;
		if (boatTurnRate < -maxTurnRate)
			boatTurnRate = -maxTurnRate;
	}

	if (key == GLFW_KEY_RIGHT && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		boatTurnRate += turnImpulse;
		if (boatTurnRate > maxTurnRate)
			boatTurnRate = maxTurnRate;
	}

	if (key == GLFW_KEY_B && action == GLFW_PRESS)
		startFlock();

	if (key == GLFW_KEY_F && action == GLFW_PRESS)
		startFin();

	if (key == GLFW_KEY_G && action == GLFW_PRESS)
		startCross();

	// swap the setting
	if (key == GLFW_KEY_T && action == GLFW_PRESS)
	{
		inDesert = !inDesert;
		sceneChanged = true;
	}

	if (key == GLFW_KEY_J && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		float along = riverPlace(boatPosition).x + segmentSteps * riverStepLength;
		glm::vec3 p = riverPoint(along, 0.0f);
		glm::vec3 forward = glm::normalize(riverPoint(along + 1.0f, 0.0f) - p);

		boatPosition = p;
		boatHeading = atan2f(forward.x, -forward.z);
		boatSpeed = 0.0f;
		boatTurnRate = 0.0f;
	}

	if (key == GLFW_KEY_R && action == GLFW_PRESS)
	{
		placeBoatOnRiver();
		boatSpeed = 0.0f;
		boatTurnRate = 0.0f;
	}

	if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
		glfwSetWindowShouldClose(window, GL_TRUE);
}

