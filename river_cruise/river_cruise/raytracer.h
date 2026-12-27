#ifndef RAYTRACER_H
#define RAYTRACER_H

#include <glm/glm.hpp>
#include <vector>

void traceFrame(std::vector<unsigned char> &pixels, std::vector<float> &depths,
    int width, int height, glm::mat4 view, glm::mat4 projection,
    glm::vec3 lightPosition, glm::vec3 lightIntensity,
    const std::vector<glm::vec4> &spheres);

#endif