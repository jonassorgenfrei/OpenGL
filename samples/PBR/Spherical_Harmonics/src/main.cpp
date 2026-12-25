/*
 *  Spherical Harmonics
 *
 *  Compare the detail needed for a reflection with that needed for diffuse lighting.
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
#include <cstdio>
#include <iostream>

void processInput(GLFWwindow* window, float deltaTime);
void projectEnvironment(const float* data, int width, int height, Shader& shader);

// settings
const unsigned int SCR_WIDTH = 1280;
const unsigned int SCR_HEIGHT = 640;
const int BANDS = 9;
const char* hdrNames[] = {"Empty workshop", "Newport loft", "Thatch chapel"};
const char* hdrPaths[] = {
	"content/images/empty_workshop_2k.hdr",
	"content/images/newport_loft.hdr",
	"content/images/thatch_chapel_2k.hdr"
};

int hdrImage = 1;
int level = 0;
float rotation = 0.0f;
bool showSphere = true;
bool mirror = false;
bool smoothBands = true;

int main()
{
	std::cout << "PBR - Spherical Harmonics" << std::endl;
	GLFWwindow* window = sample_window::create(SCR_WIDTH, SCR_HEIGHT, "PBR - Spherical Harmonics");
	if (!window)
		return -1;

	Shader shader(FileSystem::getSamplePath("shader/environment.vert").c_str(),
	              FileSystem::getSamplePath("shader/environment.frag").c_str());
	Shader irradianceShader(FileSystem::getSamplePath("shader/environment.vert").c_str(),
	                        FileSystem::getSamplePath("shader/irradiance.frag").c_str());
	shader.use();
	shader.setInt("environmentMap", 0);
	shader.setInt("diffuseMap", 1);
	irradianceShader.use();
	irradianceShader.setInt("environmentMap", 0);

	// The vertex shader generates the screen quad from gl_VertexID.
	unsigned int quadVAO;
	glGenVertexArrays(1, &quadVAO);
	glBindVertexArray(quadVAO);

	// Texture 0 stores the original HDRI. Texture 1 holds the diffuse reference
	// for level 0, computed independently of the spherical harmonics.
	unsigned int textures[2];
	glGenTextures(2, textures);
	for (int i = 0; i < 2; ++i)
	{
		glActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, textures[i]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	}

	const int diffuseWidth = 128, diffuseHeight = 64;
	glBindTexture(GL_TEXTURE_2D, textures[1]);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, diffuseWidth, diffuseHeight, 0, GL_RGB, GL_FLOAT, nullptr);
	unsigned int captureFBO;
	glGenFramebuffers(1, &captureFBO);
	glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);

	sample_help::initialize(window, {
		{"Esc", "Exit sample"},
		{"F2", "Switch to fullscreen"},
		{"0", "Original HDRI"},
		{"1 - 9", "Select number of SH bands"},
		{"Left / Right", "Rotate environment"},
		{"R", "Reset rotation"},
		{"N", "Next HDRI"},
		{"W", "Toggle SH smoothing"},
		{"S", "Show / hide sphere"},
		{"M", "Toggle mirror / rough sphere"}
	});

	stbi_set_flip_vertically_on_load(true);
	int loadedImage = -1;
	int width = 0, height = 0, nrComponents;
	float lastFrame = glfwGetTime();

	// render loop
	// -----------
	while (!glfwWindowShouldClose(window))
	{
		float currentFrame = glfwGetTime();
		processInput(window, currentFrame - lastFrame);
		lastFrame = currentFrame;

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, textures[0]);
		glBindVertexArray(quadVAO);

		// Project once per HDRI. Rotation and band changes reuse the same coefficients.
		if (hdrImage != loadedImage)
		{
			const std::string path = FileSystem::getPath(hdrPaths[hdrImage]);
			float* data = stbi_loadf(path.c_str(), &width, &height, &nrComponents, 3);
			if (!data)
			{
				std::cerr << "Failed to load HDR image: " << path << std::endl;
				break;
			}
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, width, height, 0, GL_RGB, GL_FLOAT, data);
			glGenerateMipmap(GL_TEXTURE_2D);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
			shader.use();
			projectEnvironment(data, width, height, shader);
			stbi_image_free(data);

			glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
			glViewport(0, 0, diffuseWidth, diffuseHeight);
			irradianceShader.use();
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
			loadedImage = hdrImage;
			lastFrame = glfwGetTime();
		}

		// Preserve the 2:1 panorama and the circular silhouette of the sphere.
		int w, h;
		glfwGetFramebufferSize(window, &w, &h);
		int mapHeight = std::min(h, w / 2);
		glViewport((w - 2 * mapHeight) / 2, (h - mapHeight) / 2, 2 * mapHeight, mapHeight);
		glClearColor(0.05f, 0.05f, 0.05f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);

		shader.use();
		shader.setInt("level", level);
		shader.setFloat("rotation", glm::radians(rotation));
		shader.setBool("showSphere", showSphere);
		shader.setBool("mirror", mirror);
		shader.setBool("smoothBands", smoothBands);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, textures[1]);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

		// Compare just the data needed to represent the radiance. RGB16F uses
		// 6 bytes per texel and a packed RGB float coefficient uses 12 bytes.
		int count = level * level;
		const int imageBytes = width * height * 6;
		const int selectedBytes = level == 0 ? imageBytes : count * 3 * sizeof(float);
		// Level 0 is the reference (1:1). Keep enough decimals to distinguish
		// even a single RGB coefficient from a 100% saving.
		const double ratio = double(imageBytes) / selectedBytes;
		char storage[96];
		std::snprintf(storage, sizeof(storage), "Storage ratio (original / selected)  %.0f:1  |  %.4f%% saved",
		              ratio, 100.0 * (1.0 - 1.0 / ratio));
		std::string selection = "Level " + std::to_string(level);
		if (level == 0)
			selection += "  |  Original HDRI";
		else
			selection += "  |  " + std::to_string(count) + (count == 1 ? " RGB coefficient" : " RGB coefficients")
			           + "  |  " + std::to_string(selectedBytes) + " B (RGB32F)"
			           + (smoothBands ? "  |  Smoothed" : "  |  Raw");
		sample_help::render(0, {
			selection + "  |  Dome " + std::to_string(int(rotation)) + " deg",
			std::string(hdrNames[hdrImage]) + "  |  " + std::to_string(width) + " x " + std::to_string(height)
				+ "  |  " + std::to_string(imageBytes / 1024) + " KiB (RGB16F base image)"
				+ (showSphere ? (mirror ? "  |  M: Mirror" : "  |  M: Rough") : "  |  Sphere hidden"),
			storage
		});
		glfwSwapBuffers(window);
		glfwPollEvents();
	}

	glDeleteVertexArrays(1, &quadVAO);
	glDeleteTextures(2, textures);
	glDeleteFramebuffers(1, &captureFBO);
	sample_help::shutdown();
	glfwTerminate();
	return loadedImage == hdrImage ? 0 : -1;
}

// Project each color channel onto the real spherical harmonics.
// --------------------------------------------------------------
void projectEnvironment(const float* data, int width, int height, Shader& shader)
{
	glm::dvec3 coefficients[BANDS * BANDS] = {};
	const double dPhi = glm::two_pi<double>() / width;
	const double dTheta = glm::pi<double>() / height;

	for (int row = 0; row < height; ++row)
	{
		// After flipping, the first row is near the south pole. Rows near either
		// pole cover less solid angle than rows near the equator.
		double theta = glm::pi<double>() - (row + 0.5) * dTheta;
		double z = std::cos(theta);
		double radius = std::sin(theta);
		double solidAngle = radius * dTheta * dPhi;

		// The basis separates into longitude and latitude. First sum each
		// longitude mode over the row. This avoids evaluating 81 terms per pixel.
		glm::dvec3 cosine[BANDS] = {}, sine[BANDS] = {};
		for (int col = 0; col < width; ++col)
		{
			double phi = (col + 0.5) * dPhi - glm::pi<double>();
			const float* pixel = data + 3 * (row * width + col);
			glm::dvec3 light = glm::dvec3(pixel[0], pixel[1], pixel[2]) * solidAngle;
			cosine[0] += light;
			for (int m = 1; m < BANDS; ++m)
			{
				cosine[m] += light * std::cos(m * phi);
				sine[m] += light * std::sin(m * phi);
			}
		}

		// Normalized associated Legendre functions, starting at Y_00.
		// For each order m, start on the diagonal l = m, then increase l.
		// The real sine/cosine pair needs sqrt(2) for nonzero orders.
		double diagonal = 1.0 / std::sqrt(4.0 * glm::pi<double>());
		for (int m = 0; m < BANDS; ++m)
		{
			if (m > 0)
				diagonal *= radius * std::sqrt((2.0 * m + 1.0) / (2.0 * m));

			double previous = 0.0, current = diagonal;
			for (int l = m; l < BANDS; ++l)
			{
				// Degree l occupies indices l*l through (l+1)^2 - 1.
				int center = l * (l + 1);
				double weight = m == 0 ? current : std::sqrt(2.0) * current;
				coefficients[center + m] += cosine[m] * weight;
				if (m > 0)
					coefficients[center - m] += sine[m] * weight;

				// Three-term recurrence for degree l+1. The previous term
				// vanishes at l = m, leaving just the linear factor in z.
				double a = std::sqrt((4.0 * (l + 1) * (l + 1) - 1.0) / ((l + 1) * (l + 1) - m * m));
				double b = l == m ? 0.0 : std::sqrt((l * l - m * m) / (4.0 * l * l - 1.0));
				double next = a * (z * current - b * previous);
				previous = current;
				current = next;
			}
		}
	}

	for (int i = 0; i < BANDS * BANDS; ++i)
		shader.setVec3("coefficients[" + std::to_string(i) + "]", glm::vec3(coefficients[i]));
}

void processInput(GLFWwindow* window, float deltaTime)
{
	if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
		glfwSetWindowShouldClose(window, true);

	if (glfwGetKey(window, GLFW_KEY_F2) == GLFW_PRESS && !glfwGetWindowMonitor(window))
	{
		const GLFWvidmode* mode = glfwGetVideoMode(glfwGetPrimaryMonitor());
		glfwSetWindowMonitor(window, glfwGetPrimaryMonitor(), 0, 0, mode->width, mode->height, mode->refreshRate);
	}

	for (int i = 0; i <= BANDS; ++i)
		if (glfwGetKey(window, GLFW_KEY_0 + i) == GLFW_PRESS)
			level = i;

	if (glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS)
		rotation -= 60.0f * deltaTime;
	if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS)
		rotation += 60.0f * deltaTime;
	rotation = glm::mod(rotation, 360.0f);
	if (glfwGetKey(window, GLFW_KEY_R) == GLFW_PRESS)
		rotation = 0.0f;

	static bool nextPressed = false, spherePressed = false;
	static bool windowPressed = false, materialPressed = false;
	bool next = glfwGetKey(window, GLFW_KEY_N) == GLFW_PRESS;
	bool sphere = glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS;
	bool windowKey = glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS;
	bool material = glfwGetKey(window, GLFW_KEY_M) == GLFW_PRESS;
	if (next && !nextPressed)
		hdrImage = (hdrImage + 1) % 3;
	if (sphere && !spherePressed)
		showSphere = !showSphere;
	if (windowKey && !windowPressed)
		smoothBands = !smoothBands;
	if (material && !materialPressed)
		mirror = !mirror;
	nextPressed = next;
	spherePressed = sphere;
	windowPressed = windowKey;
	materialPressed = material;
}
