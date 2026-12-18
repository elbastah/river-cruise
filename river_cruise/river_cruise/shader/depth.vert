#version 330 core

layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec2 vertexUV;

uniform mat4 depthMatrix;

out vec2 uv;

void main()
{
    gl_Position = depthMatrix * vec4(vertexPosition, 1);
    uv = vertexUV;
}