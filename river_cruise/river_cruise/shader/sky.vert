#version 330 core

// Input
layout(location = 0) in vec3 vertexPosition;

// Vertex's UV input to this vertex shader
layout(location = 2) in vec2 vertexUV;

out vec2 uv;

// Matrix for vertex transformation
uniform mat4 MVP;

void main() {
    // Transform vertex
    gl_Position = MVP * vec4(vertexPosition, 1);

    // Pass vertex UV to the fragment shader
    uv = vertexUV;
}