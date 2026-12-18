#version 330 core

in vec2 uv;

uniform sampler2D textureSampler;

void main()
{
    // the leaf cards are cut out by their alpha, so their shadows must be too
    if (texture(textureSampler, uv).a < 0.5)
        discard;
}