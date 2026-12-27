cmake_minimum_required(VERSION 3.0)
project(river_cruise)

find_package(OpenGL REQUIRED)
set (CMAKE_CXX_STANDARD 11)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_subdirectory(external)

include_directories(
	external/glfw-3.1.2/include/
	external/glm-0.9.7.1/
	external/glad-opengl-3.3/include/
	external/tinygltf-2.9.3/
	river_cruise/
)

add_executable(river_cruise
		river_cruise/main.cpp
		river_cruise/render/shader.cpp
		river_cruise/raytracer.cpp
)
target_link_libraries(river_cruise
	${OPENGL_LIBRARY}
	glfw
	glad
)

#add_executable(lab4_character
#	lab4/lab4_character.cpp
#	lab4/render/shader.cpp
#)
#target_link_libraries(river_cruise
#	${OPENGL_LIBRARY}
#	glfw
#	glad
#)