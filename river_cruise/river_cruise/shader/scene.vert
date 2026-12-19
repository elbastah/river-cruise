#version 330 core

// Input
layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec2 vertexUV;
layout(location = 2) in vec3 vertexNormal;
layout(location = 3) in vec4 jointIndices;
layout(location = 4) in vec4 jointWeights;

// Matrices for vertex transformation
uniform mat4 MVP;
uniform mat4 M;

// How far the texture has slid along the river (0 for everything but the water)
uniform float uvScroll;

// 0 for anything without a skeleton (everything but the bird)
uniform float skinned;
uniform mat4 jointMatrices[40];

// Output data, to be interpolated for each fragment
out vec2 uv;
out vec3 worldPosition;
out vec3 worldNormal;

void main() {
    vec4 position = vec4(vertexPosition, 1);
    vec3 normal = vertexNormal;

    // linear blend skinning: the vertex follows up to four joints at once
    if (skinned > 0.5) {
        mat4 skinMatrix =
            jointWeights.x * jointMatrices[int(jointIndices.x)]
            + jointWeights.y * jointMatrices[int(jointIndices.y)]
            + jointWeights.z * jointMatrices[int(jointIndices.z)]
            + jointWeights.w * jointMatrices[int(jointIndices.w)];
        position = skinMatrix * position;
        normal = (skinMatrix * vec4(vertexNormal, 0.0)).xyz;
    }

    // Transform vertex
    gl_Position = MVP * position;

    // Pass vertex UV to the fragment shader, slid along the river
    uv = vertexUV + vec2(0.0, uvScroll);

    // position post scale + translate by M
    worldPosition = (M * position).xyz;

    // the model matrix turns the object, so turn its normals with it
    worldNormal = normalize((M * vec4(normal, 0.0)).xyz);
}