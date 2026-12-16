#version 330 core

// Input
layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec2 vertexUV;
layout(location = 2) in vec3 vertexNormal;

// Matrices for vertex transformation
uniform mat4 MVP;
uniform mat4 M;

// How far the texture has slid along the river (0 for everything but the water)
uniform float uvScroll;

// Output data, to be interpolated for each fragment
out vec2 uv;
out vec3 worldPosition;
out vec3 worldNormal;

void main() {
    // Transform vertex
    gl_Position = MVP * vec4(vertexPosition, 1);

    // Pass vertex UV to the fragment shader, slid along the river
    uv = vertexUV + vec2(0.0, uvScroll);

    // position post scale + translate by M
    worldPosition = (M * vec4(vertexPosition, 1)).xyz;

    // the model matrix turns the object, so turn its normals with it
    worldNormal = normalize((M * vec4(vertexNormal, 0.0)).xyz);
}