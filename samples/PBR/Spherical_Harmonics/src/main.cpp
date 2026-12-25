/*
 *  Spherical Harmonics
 *
 *  How much of an HDR environment can we describe with just nine RGB values?
 */
#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include "stb_image.h"
#include "modules/shader_m.h"
#include "modules/filesystem.h"
#include "modules/window.h"
#include "modules/help_overlay.h"

#include <algorithm>
#include <cmath>
#include <iostream>

void processInput(GLFWwindow* window);
void projectEnvironment(const float* data, int width, int height, Shader& shader);

// settings
const unsigned int SCR_WIDTH = 1280;
const unsigned int SCR_HEIGHT = 640;

int level = 0;
const char* levelNames[] = {
	"Level 0  |  Original HDRI",
	"Level 1  |  l = 0  |  1 RGB coefficient",
	"Level 2  |  l = 0, 1  |  4 RGB coefficients",
	"Level 3  |  l = 0, 1, 2  |  9 RGB coefficients"
};

int main()
{
	std::cout << "PBR - Spherical Harmonics" << std::endl;
	GLFWwindow* window = sample_window::create(SCR_WIDTH, SCR_HEIGHT, "PBR - Spherical Harmonics");
	if (!window)
		return -1;

	// Load linear radiance. After flipping, the first row lies near the south pole.
	// ----------------------------------------------------------------------
	const std::string path = FileSystem::getPath("content/images/empty_workshop_2k.hdr");
	stbi_set_flip_vertically_on_load(true);
	int width, height, nrComponents;
	float* data = stbi_loadf(path.c_str(), &width, &height, &nrComponents, 3);
	if (!data)
	{
		std::cerr << "Failed to load HDR image: " << path << std::endl;
		glfwTerminate();
		return -1;
	}

	unsigned int hdrTexture;
	glGenTextures(1, &hdrTexture);
	glBindTexture(GL_TEXTURE_2D, hdrTexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, width, height, 0, GL_RGB, GL_FLOAT, data);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

	// Project once. Changing the level only changes how many terms the shader adds.
	Shader shader(FileSystem::getSamplePath("shader/environment.vert").c_str(),
	              FileSystem::getSamplePath("shader/environment.frag").c_str());
	shader.use();
	shader.setInt("environmentMap", 0);
	projectEnvironment(data, width, height, shader);
	stbi_image_free(data);

	sample_help::initialize(window, {
		{"Esc", "Exit sample"},
		{"F2", "Switch to fullscreen"},
		{"0", "Original HDRI"},
		{"1", "Average radiance"},
		{"2", "Add linear terms"},
		{"3", "Add quadratic terms"}
	});

	// The vertex shader generates the screen quad from gl_VertexID.
	unsigned int quadVAO;
	glGenVertexArrays(1, &quadVAO);

	// render loop
	// -----------
	while (!glfwWindowShouldClose(window))
	{
		processInput(window);

		// Keep the full 2:1 panorama visible when the window changes size.
		int w, h;
		glfwGetFramebufferSize(window, &w, &h);
		int mapHeight = std::min(h, w / 2);
		glViewport((w - 2 * mapHeight) / 2, (h - mapHeight) / 2, 2 * mapHeight, mapHeight);
		glClearColor(0.05f, 0.05f, 0.05f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);

		shader.use();
		shader.setInt("level", level);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, hdrTexture);
		glBindVertexArray(quadVAO);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

		sample_help::render(0, {levelNames[level]});
		glfwSwapBuffers(window);
		glfwPollEvents();
	}

	glDeleteVertexArrays(1, &quadVAO);
	glDeleteTextures(1, &hdrTexture);
	sample_help::shutdown();
	glfwTerminate();
	return 0;
}

// Project the HDRI onto the first three bands of real spherical harmonics.
// -----------------------------------------------------------------------
void projectEnvironment(const float* data, int width, int height, Shader& shader)
{
	// Each band l contributes 2l + 1 orders m. Store them in order of increasing m.
	// We accumulate millions of signed contributions, so use double precision here.
	glm::dvec3 coefficients[9] = {};
	const double dPhi = glm::two_pi<double>() / width;
	const double dTheta = glm::pi<double>() / height;

	for (int row = 0; row < height; ++row)
	{
		// Equal areas in the panorama do not cover equal areas on the sphere.
		// Near the poles a row wraps around a much smaller circle.
		double theta = glm::pi<double>() - (row + 0.5) * dTheta;
		double radius = std::sin(theta);
		double solidAngle = radius * dTheta * dPhi;

		for (int col = 0; col < width; ++col)
		{
			// Evaluate at the texel center, using +Z as the polar axis.
			double phi = (col + 0.5) * dPhi - glm::pi<double>();
			double x = radius * std::cos(phi);
			double y = radius * std::sin(phi);
			double z = std::cos(theta);

			// Real, orthonormal Y_lm written as polynomials of a unit direction.
			// Use exactly the same order and signs for reconstruction in environment.frag.
			double basis[9] = {
				0.282095,
				0.488603 * y, 0.488603 * z, 0.488603 * x,
				1.092548 * x * y, 1.092548 * y * z, 0.315392 * (3.0 * z * z - 1.0),
				1.092548 * x * z, 0.546274 * (x * x - y * y)
			};

			// c_lm = integral of radiance * Y_lm over the sphere, one sum per color.
			const float* pixel = data + 3 * (row * width + col);
			glm::dvec3 radiance(pixel[0], pixel[1], pixel[2]);
			for (int i = 0; i < 9; ++i)
				coefficients[i] += radiance * basis[i] * solidAngle;
		}
	}

	for (int i = 0; i < 9; ++i)
		shader.setVec3("coefficients[" + std::to_string(i) + "]", glm::vec3(coefficients[i]));
}

void processInput(GLFWwindow* window)
{
	if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
		glfwSetWindowShouldClose(window, true);

	if (glfwGetKey(window, GLFW_KEY_F2) == GLFW_PRESS && !glfwGetWindowMonitor(window))
	{
		const GLFWvidmode* mode = glfwGetVideoMode(glfwGetPrimaryMonitor());
		glfwSetWindowMonitor(window, glfwGetPrimaryMonitor(), 0, 0, mode->width, mode->height, mode->refreshRate);
	}

	for (int i = 0; i <= 3; ++i)
		if (glfwGetKey(window, GLFW_KEY_0 + i) == GLFW_PRESS)
			level = i;
}
