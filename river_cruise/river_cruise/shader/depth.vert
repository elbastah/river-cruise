#version 330 core

layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec2 vertexUV;
layout(location = 3) in vec4 jointIndices;
layout(location = 4) in vec4 jointWeights;

uniform mat4 depthMatrix;

// 0 for anything without a skeleton
uniform float skinned;
uniform mat4 jointMatrices[25];

out vec2 uv;

void main()
{
    vec4 position = vec4(vertexPosition, 1);

    // same as scene.vert
    if (skinned > 0.5) {
        mat4 skinMatrix =
            jointWeights.x * jointMatrices[int(jointIndices.x)]
            + jointWeights.y * jointMatrices[int(jointIndices.y)]
            + jointWeights.z * jointMatrices[int(jointIndices.z)]
            + jointWeights.w * jointMatrices[int(jointIndices.w)];
        position = skinMatrix * position;
    }

    gl_Position = depthMatrix * position;
    uv = vertexUV;
}