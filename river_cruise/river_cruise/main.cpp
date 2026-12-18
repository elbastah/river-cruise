#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

// GLTF model loader
#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <tiny_gltf.h>

#include <render/shader.h>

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

// Camera (in metres)
static glm::vec3 eye_center(0.0f, 1.2f, 0.0f);
static glm::vec3 up(0.0f, 1.0f, 0.0f);
static float FoV = 45.0f;
static float zNear = 0.1f;
static float zFar = 300.0f;

// Lighting "sun", extremely high up to fix shadow dancing
static glm::vec3 lightOffset(600.0f, 2000.0f, 600.0f);
static glm::vec3 lightPosition = lightOffset;
static glm::vec3 lightIntensity(260000.0f, 260000.0f, 260000.0f);

// Shadow mapping
static const int shadowMapSize = 4096;
static int framebufferWidth = 0;
static int framebufferHeight = 0;
static const float shadowRadius = 60.0f;
static const glm::vec3 lightUp(0.0f, 0.0f, 1.0f);
static const float shadowExtent = shadowRadius * 1.2f;
static const float depthNear = 2080.0f;
static const float depthFar = 2280.0f;
static glm::mat4 lightVP;

static GLuint depthFBO;
static GLuint depthTexture;
static GLuint depthProgramID;
static GLuint depthMatrixID;
static GLuint depthSamplerID;

// boat
static glm::vec3 boatPosition(0.0f, 0.0f, 0.0f);
static float boatHeading = 0.0f;	// radians, 0 = facing -z
static float boatSpeed = 0.0f;		// metres per second along the heading
static float boatTurnRate = 0.0f;	// radians per second

// rowing, key press triggers impulse, drag slows the boat again
static const float rowImpulse = 0.9f;
static const float turnImpulse = 0.35f;
static const float maxSpeed = 5.0f;
static const float drag = 0.8f;
static const float turnDrag = 2.5f;
static const float maxTurnRate = 1.0f;

// river
static const float riverHalfWidth = 4.0f;
static const float flowSpeed = 0.06f;

// river centre line, sampled every riverStepLength metres (temporarily straight)
static const int riverSteps = 300;
static const float riverStepLength = 5.0f;
static const float riverStartZ = 200.0f;
static const float textureTileLength = 8.0f;	// metres of river per texture tile
static std::vector<glm::vec3> riverCentre;		// a point on the centre line
static std::vector<glm::vec3> riverRight;		// across the river, to the right

// The banks
static const float bankSlopeWidth = 2.0f;	// how far the slope reaches back from the water
static const float bankHeight = 0.6f;		// how far the ground sits above the water
static const float backdropAcross = 24.0f;	// how far out the painted forest stands
static const float backdropHeight = 13.0f;	// how tall it is, kept in proportion to the distance
static const float backdropTile = 80.0f;	// metres of river per repeat of the texture
static const float bankGroundWidth = 40.0f;	// how far the flat ground reaches back

static void buildCentreLine() {
	for (int i = 0; i <= riverSteps; i++) {
		riverCentre.push_back(glm::vec3(0.0f, 0.0f, riverStartZ - i * riverStepLength));
		riverRight.push_back(glm::vec3(1.0f, 0.0f, 0.0f));
	}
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

// How far away each is still worth drawing. Lower these first if the frame rate drops.
static const float treeDrawDistance = 110.0f;
static const float bushDrawDistance = 80.0f;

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
	GLuint textureSamplerID;
	GLuint textureID;
	GLuint programID;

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

	void initialize(const char *filename) {
		if (!loadModel(model, filename)) {
			return;
		}

		// Prepare buffers for rendering
		primitiveObjects = bindModel(model);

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
		lightMatrixID = glGetUniformLocation(programID, "lightVP");
		shadowMapID = glGetUniformLocation(programID, "shadowMap");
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

				if (vaa > -1) {
					glEnableVertexAttribArray(vaa);
					glVertexAttribPointer(vaa, size, accessor.componentType,
										accessor.normalized ? GL_TRUE : GL_FALSE,
										byteStride, BUFFER_OFFSET(accessor.byteOffset));
				} else {
					std::cout << "vaa missing: " << attrib.first << std::endl;
				}
			}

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
		glUniform1i(depthSamplerID, 0);

		drawModel(primitiveObjects, model);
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
	GLuint textureSamplerID;
	GLuint programID;
	GLuint lightMatrixID;
	GLuint shadowMapID;

	float tileLength;	// metres of river per repeat of the texture
	float uvScroll;		// how far the texture has slid, only for the water
	float shadowed;		// 0 for the backdrop, which takes no shadows

	void begin(float tile) {
		tileLength = tile;
		uvScroll = 0.0f;
		shadowed = 1.0f;
	}

	void addLane(float offsetA, float heightA, float offsetB, float heightB) {
		int base = (int)(vertex_buffer_data.size() / 3);

		float dx = offsetB - offsetA;
		float dh = heightB - heightA;

		for (int i = 0; i <= riverSteps; i++) {
			glm::vec3 c = riverCentre[i];
			glm::vec3 r = riverRight[i];
			float v = (i * riverStepLength) / tileLength;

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
	void addWall(float side, float across, float footHeight, float height) {
		int base = (int)(vertex_buffer_data.size() / 3);

		for (int i = 0; i <= riverSteps; i++) {
			glm::vec3 c = riverCentre[i];
			glm::vec3 r = riverRight[i];
			float u = (i * riverStepLength) / tileLength;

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

	void upload(const char *texturePath) {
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
	Strip backdrop;

	void initialize(const char *groundTexture, const char *backdropTexture) {
		water.begin(textureTileLength);
		water.addLane(-riverHalfWidth, 0.0f, riverHalfWidth, 0.0f);
		water.upload("../river_cruise/texture/water.png");

		// ground, slope, slope, ground. Each lane is listed with its lower-x
		// side first, so the triangles all wind the same way and face up.
		float edge = riverHalfWidth;
		float top = riverHalfWidth + bankSlopeWidth;
		float out = top + bankGroundWidth;

		bank.begin(textureTileLength);
		bank.addLane(-out, bankHeight, -top, bankHeight);
		bank.addLane(-top, bankHeight, -edge, 0.0f);
		bank.addLane(edge, 0.0f, top, bankHeight);
		bank.addLane(top, bankHeight, out, bankHeight);
		bank.upload(groundTexture);

		backdrop.begin(backdropTile);
		// don't put shadows on a painted backdrop
		backdrop.shadowed = 0.0f;
		backdrop.addWall(-1.0f, backdropAcross, bankHeight, backdropHeight);
		backdrop.addWall(1.0f, backdropAcross, bankHeight, backdropHeight);
		backdrop.upload(backdropTexture);
	}

	// the current carries the water downstream
	void flow(float deltaTime) {
		water.uvScroll -= flowSpeed * deltaTime;
	}

	void renderGround(glm::mat4 cameraMatrix) {
		water.render(cameraMatrix);
		bank.render(cameraMatrix);
	}

	void renderBackdrop(glm::mat4 cameraMatrix) {
		backdrop.render(cameraMatrix);
	}

	void cleanup() {
		water.cleanup();
		bank.cleanup();
		backdrop.cleanup();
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

		land.initialize("../river_cruise/texture/jungle_floor.png",
			"../river_cruise/texture/jungle_backdrop.png");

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

		srand(20261216);

		for (int i = 0; i < riverSteps; i++) {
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
					// A wide range, so some trees sit low enough to close the gap
					// between the canopy and the undergrowth
					p.scale = 0.4f + (rand() % 100) / 100.0f * 0.9f;

					// The nearest the trunk may stand is where its own edge meets the
					// water, so a tree can grow on the slope but never over the river.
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
					// Bushes have no trunk to expose, so they may sit on the slope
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
		float reach = depth ? shadowRadius : treeDrawDistance;

		for (int t = 0; t < treeTypes; t++) {
			if (!hasTrunk[t])
				continue;
			for (size_t k = 0; k < trees.size(); k++) {
				Placement &p = trees[k];
				if (p.type != t)
					continue;
				if (glm::distance(p.position, boatPosition) > reach)
					continue;
				if (depth)
					treeSolid[t].renderDepth(matrix, placementMatrix(p));
				else
					treeSolid[t].render(matrix, placementMatrix(p));
			}
		}
	}

	// leaves
	void renderCards(glm::mat4 matrix, bool depth) {
		float treeReach = depth ? shadowRadius : treeDrawDistance;
		float bushReach = depth ? shadowRadius : bushDrawDistance;

		glDisable(GL_CULL_FACE);

		for (int t = 0; t < treeTypes; t++) {
			for (size_t k = 0; k < trees.size(); k++) {
				Placement &p = trees[k];
				if (p.type != t)
					continue;
				if (glm::distance(p.position, boatPosition) > treeReach)
					continue;
				if (depth)
					treeCard[t].renderDepth(matrix, placementMatrix(p));
				else
					treeCard[t].render(matrix, placementMatrix(p));
			}
		}
		for (int t = 0; t < bushTypes; t++) {
			for (size_t k = 0; k < bushes.size(); k++) {
				Placement &p = bushes[k];
				if (p.type != t)
					continue;
				if (glm::distance(p.position, boatPosition) > bushReach)
					continue;
				if (depth)
					bush[t].renderDepth(matrix, placementMatrix(p));
				else
					bush[t].render(matrix, placementMatrix(p));
			}
		}

		glEnable(GL_CULL_FACE);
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

// Which way the boat is pointing
static glm::vec3 boatForward() {
	return glm::vec3(sin(boatHeading), 0.0f, -cos(boatHeading));
}

// Row, turn, and let drag slow it down again; then keep it between the banks
static void moveBoat(float deltaTime) {
	boatHeading += boatTurnRate * deltaTime;
	boatPosition += boatForward() * boatSpeed * deltaTime;

	boatSpeed -= boatSpeed * drag * deltaTime;
	boatTurnRate -= boatTurnRate * turnDrag * deltaTime;

	if (boatPosition.x < -riverHalfWidth + 1.5f)
		boatPosition.x = -riverHalfWidth + 1.5f;
	if (boatPosition.x > riverHalfWidth - 1.5f)
		boatPosition.x = riverHalfWidth - 1.5f;
}

// The boat model lies along x, so turn it to face the heading. It is lowered
// slightly so the hull sits in the water rather than on it.
static glm::mat4 boatMatrix() {
	glm::mat4 m = glm::translate(glm::mat4(1.0f), boatPosition + glm::vec3(0.0f, -0.12f, 0.0f));
	return glm::rotate(m, glm::radians(90.0f) - boatHeading, glm::vec3(0.0f, 1.0f, 0.0f));
}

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
	initializeShadowMap();

	Skybox sky;
	sky.initialize();

	Jungle jungle;
	jungle.initialize();

	Model boat;
	boat.initialize("../river_cruise/model/boat/boat.gltf");

	// Camera setup
	glm::mat4 viewMatrix, projectionMatrix;
	projectionMatrix = glm::perspective(glm::radians(FoV), (float)windowWidth / windowHeight, zNear, zFar);
	// sun's camera
	glm::mat4 lightViewMatrix, lightProjectionMatrix;
	lightProjectionMatrix = glm::ortho(-shadowExtent, shadowExtent, -shadowExtent, shadowExtent, depthNear, depthFar);

	// Time and frame rate tracking
	static double lastTime = glfwGetTime();
	float fTime = 0.0f;			// Time for measuring fps
	unsigned long frames = 0;

	// Main loop
	do
	{
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		// Update states for animation
		double currentTime = glfwGetTime();
		float deltaTime = float(currentTime - lastTime);
		lastTime = currentTime;

		moveBoat(deltaTime);
		jungle.flow(deltaTime);

		// the sun stays above the boat, so the river is lit the same wherever we are
		lightPosition = boatPosition + lightOffset;

		// the camera sits in the boat, looking ahead
		glm::vec3 forward = boatForward();
		eye_center = boatPosition + glm::vec3(0.0f, 1.1f, 0.0f) - forward * 0.6f;
		viewMatrix = glm::lookAt(eye_center, eye_center + forward, up);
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
		jungle.renderDepth(lightVP);
		boat.renderDepth(lightVP, boatMatrix());
		glDisable(GL_POLYGON_OFFSET_FILL);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glViewport(0, 0, framebufferWidth, framebufferHeight);

		// pass 2
		sky.render(vp, eye_center);
		jungle.render(vp);
		boat.render(vp, boatMatrix());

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
	jungle.cleanup();
	boat.cleanup();

	glDeleteFramebuffers(1, &depthFBO);
	glDeleteTextures(1, &depthTexture);
	glDeleteProgram(depthProgramID);

	// Close OpenGL window and terminate GLFW
	glfwTerminate();

	return 0;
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

	if (key == GLFW_KEY_R && action == GLFW_PRESS)
	{
		boatPosition = glm::vec3(0.0f, 0.0f, 0.0f);
		boatHeading = 0.0f;
		boatSpeed = 0.0f;
		boatTurnRate = 0.0f;
	}

	if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
		glfwSetWindowShouldClose(window, GL_TRUE);
}
