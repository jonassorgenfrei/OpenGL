/**
 * Irradiance Volume and Spherical Harmonics
 */
#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "modules/shader_m.h"
#include "modules/camera.h"
#include "modules/sample_input.h"
#include "modules/filesystem.h"
#include "modules/window.h"
#include "modules/help_overlay.h"

#include <iostream>
#include <cmath>
#include <vector>
#include <string>

// callbacks
void framebuffer_size_callback(GLFWwindow* window, int width, int height);
void mouse_callback(GLFWwindow* window, double xpos, double ypos);
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset);
void processInput(GLFWwindow *window);

// settings
const unsigned int SCR_WIDTH = 800;
const unsigned int SCR_HEIGHT = 600;

// camera
Camera camera(glm::vec3(0.0f, 0.0f, 9.0f));
bool firstMouse = true;
float lastX = SCR_WIDTH / 2.0;
float lastY = SCR_HEIGHT / 2.0;

// timing
float deltaTime = 0.0f; // time between current frame and last frame
float lastFrame = 0.0f; // time of last frame

// A regular grid stores the first three bands (1 + 3 + 5 RGB coefficients).
const int gridSize = 5;
const glm::vec3 extent(3.0f, 1.5f, 1.5f);
const float PI = 3.14159265f;
bool showProbes = false;
bool interpolate = true;
bool paused = false;
int bands = 3;

struct Panel
{
	glm::vec3 center;
	glm::vec3 right, up; // half edges
	glm::vec3 radiance;
};

// Treat the static surfaces as patches of known outgoing radiance.
// The colored walls stand in for diffuse bounce light from a previous lighting pass.
const Panel panels[] = {
	{ {-3.5f, 0, 0}, {0, 0, 2}, {0, 2, 0}, {1.8f, 0.13f, 0.04f} },
	{ { 3.5f, 0, 0}, {0, 0, 2}, {0, 2, 0}, {0.04f, 0.45f, 2.0f} },
	{ {0, -2, 0}, {3.5f, 0, 0}, {0, 0, 2}, {0.06f, 0.06f, 0.06f} },
	{ {0, 0, -2}, {3.5f, 0, 0}, {0, 2, 0}, {0.025f, 0.03f, 0.04f} },
	{ {0, 2, 0}, {1.4f, 0, 0}, {0, 0, 1}, {4.0f, 3.8f, 3.4f} }
};

glm::vec3 probePosition(int x, int y, int z);
void bakeIrradianceVolume(unsigned int textures[]);
void renderSphere();
void renderPanel(const Panel &panel);

int main()
{
	// glfw: initialize and configure
	// ------------------------------
	glfwInit();
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

	#ifdef __APPLE__
		glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE); // uncomment this statement to fix compilation on OS X
	#endif

	// glfw window creation
	// --------------------
	GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "LearnOpenGL", NULL, NULL);

	if (window == NULL)
	{
		std::cout << "Failed to create GLFW window" << std::endl;
		sample_help::shutdown();
		glfwTerminate();
		return -1;
	}
	glfwMakeContextCurrent(window);
	glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
	glfwSetCursorPosCallback(window, mouse_callback);
	glfwSetScrollCallback(window, scroll_callback);

	//tell GLFW to capture our mouse
	glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

	// glad: load all OpenGL function pointers
	// ---------------------------------------
	if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
	{
		std::cout << "Failed to initialize GLAD" << std::endl;
		return -1;
	}

	icon(window);
	sample_help::initialize(window, {
		{"Esc", "Exit sample"},
		{"F2", "Switch to fullscreen"},
		{"W A S D", "Move camera"},
		{"Space", "Pause or resume motion"},
		{"P", "Show or hide probes"},
		{"I", "Toggle trilinear interpolation"},
		{"1 / 2 / 3", "Use 1, 4 or 9 SH coefficients"}
	});

	// configure global OpenGL state
	// -----------------------------
	glEnable(GL_DEPTH_TEST);

	// build and compile our shader program
	// ------------------------------------
	Shader shader(FileSystem::getSamplePath("shader/irradiance_volume.vert").c_str(),
	              FileSystem::getSamplePath("shader/irradiance_volume.frag").c_str());

	// bake once, before the moving receiver enters the scene
	// -----------------------------------------------------
	unsigned int textures[9];
	bakeIrradianceVolume(textures);
	shader.use();
	shader.setVec3("extent", extent);
	for (int i = 0; i < 9; ++i)
		shader.setInt("coefficients[" + std::to_string(i) + "]", i);

	float time = 0.0f;
	lastFrame = (float)glfwGetTime();

	// render loop
	// -----------
	while (!glfwWindowShouldClose(window))
	{
		float currentFrame = (float)glfwGetTime();
		deltaTime = currentFrame - lastFrame;
		lastFrame = currentFrame;

		sample_input::poll(window);
		processInput(window);
		if (!paused)
			time += deltaTime;

		int width, height;
		glfwGetFramebufferSize(window, &width, &height);
		if (width == 0 || height == 0)
			continue;

		glClearColor(0.012f, 0.015f, 0.025f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		shader.use();
		shader.setMat4("projection", glm::perspective(glm::radians(camera.Zoom), (float)width / height, 0.1f, 100.0f));
		shader.setMat4("view", camera.GetViewMatrix());
		shader.setInt("bands", bands);
		shader.setBool("interpolate", interpolate);
		for (int i = 0; i < 9; ++i)
		{
			glActiveTexture(GL_TEXTURE0 + i);
			glBindTexture(GL_TEXTURE_3D, textures[i]);
		}
		glActiveTexture(GL_TEXTURE0);

		// Draw the same surfaces that were used during the bake.
		shader.setBool("isPanel", true);
		for (const Panel &panel : panels)
		{
			shader.setVec3("radiance", panel.radiance);
			renderPanel(panel);
		}

		shader.setBool("isPanel", false);
		shader.setBool("isProbe", false);
		shader.setVec3("center", 2.25f * std::sin(time), 0.6f * std::sin(2.0f * time), 0.7f * std::cos(time));
		shader.setFloat("radius", 0.72f);
		renderSphere();

		// Each small sphere shows the directional distribution at one grid node.
		if (showProbes)
		{
			shader.setBool("isProbe", true);
			shader.setFloat("radius", 0.085f);
			for (int z = 0; z < gridSize; ++z)
				for (int y = 0; y < gridSize; ++y)
					for (int x = 0; x < gridSize; ++x)
					{
						shader.setVec3("center", probePosition(x, y, z));
						renderSphere();
					}
		}

		sample_help::render(0, {
			"SH coefficients: " + std::to_string(bands * bands) +
			(interpolate ? "    Trilinear" : "    Nearest probe") +
			(paused ? "    Paused" : "")
		});
		glfwSwapBuffers(window);
	}

	glDeleteTextures(9, textures);
	sample_help::shutdown();
	glfwTerminate();
	return 0;
}

glm::vec3 probePosition(int x, int y, int z)
{
	return -extent + 2.0f * extent * glm::vec3(x, y, z) / float(gridSize - 1);
}

// Project incoming radiance onto the real spherical harmonics Y_lm.
// The order and signs must match the reconstruction in the fragment shader.
void projectPanel(const Panel &panel, glm::vec3 position, glm::vec3 sh[])
{
	const int steps = 32;
	glm::vec3 normal = glm::normalize(glm::cross(panel.right, panel.up));
	float area = 4.0f * glm::length(glm::cross(panel.right, panel.up)) / (steps * steps);

	for (int j = 0; j < steps; ++j)
	{
		for (int i = 0; i < steps; ++i)
		{
			// Integrate over directions by visiting the center of each small patch.
			float u = 2.0f * (i + 0.5f) / steps - 1.0f;
			float v = 2.0f * (j + 0.5f) / steps - 1.0f;
			glm::vec3 ray = panel.center + u * panel.right + v * panel.up - position;
			glm::vec3 direction = glm::normalize(ray);

			// A distant or grazing patch covers less solid angle at the probe.
			float solidAngle = area * std::abs(glm::dot(normal, direction)) / glm::dot(ray, ray);
			glm::vec3 light = panel.radiance * solidAngle;
			float x = direction.x, y = direction.y, z = direction.z;

			sh[0] += light * 0.282095f;
			sh[1] += light * (0.488603f * y);
			sh[2] += light * (0.488603f * z);
			sh[3] += light * (0.488603f * x);
			sh[4] += light * (1.092548f * x * y);
			sh[5] += light * (1.092548f * y * z);
			sh[6] += light * (0.315392f * (3.0f * z * z - 1.0f));
			sh[7] += light * (1.092548f * x * z);
			sh[8] += light * (0.546274f * (x * x - y * y));
		}
	}
}

void bakeIrradianceVolume(unsigned int textures[])
{
	glm::vec3 data[9][gridSize * gridSize * gridSize];
	int index = 0;
	for (int z = 0; z < gridSize; ++z)
	{
		for (int y = 0; y < gridSize; ++y)
		{
			for (int x = 0; x < gridSize; ++x)
			{
				glm::vec3 sh[9];
				for (glm::vec3 &coefficient : sh)
					coefficient = glm::vec3(0.0f);
				for (const Panel &panel : panels)
					projectPanel(panel, probePosition(x, y, z), sh);

				// Convolve with max(dot(N, L), 0). In SH space this is one
				// scale factor per band, independent of the receiver normal.
				data[0][index] = PI * sh[0];
				for (int i = 1; i < 4; ++i)
					data[i][index] = (2.0f * PI / 3.0f) * sh[i];
				for (int i = 4; i < 9; ++i)
					data[i][index] = (PI / 4.0f) * sh[i];
				++index;
			}
		}
	}

	// One signed RGB texture per coefficient. X varies fastest in memory.
	glGenTextures(9, textures);
	for (int i = 0; i < 9; ++i)
	{
		glBindTexture(GL_TEXTURE_3D, textures[i]);
		glTexImage3D(GL_TEXTURE_3D, 0, GL_RGB16F, gridSize, gridSize, gridSize, 0, GL_RGB, GL_FLOAT, data[i]);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	}
}

void renderPanel(const Panel &panel)
{
	static unsigned int VAO = 0, VBO;
	if (VAO == 0)
	{
		glGenVertexArrays(1, &VAO);
		glGenBuffers(1, &VBO);
		glBindVertexArray(VAO);
		glBindBuffer(GL_ARRAY_BUFFER, VBO);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), (void*)0);
	}

	glm::vec3 vertices[] = {
		panel.center - panel.right - panel.up,
		panel.center + panel.right - panel.up,
		panel.center - panel.right + panel.up,
		panel.center + panel.right + panel.up
	};
	glBindVertexArray(VAO);
	glBindBuffer(GL_ARRAY_BUFFER, VBO);
	glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_DYNAMIC_DRAW);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void renderSphere()
{
	static unsigned int sphereVAO = 0;
	static unsigned int indexCount;
	if (sphereVAO == 0)
	{
		// On a unit sphere the vertex position is also the outward normal.
		const int segments = 36;
		std::vector<glm::vec3> positions;
		std::vector<unsigned int> indices;
		for (int y = 0; y <= segments; ++y)
		{
			float theta = PI * y / segments;
			for (int x = 0; x <= segments; ++x)
			{
				float phi = 2.0f * PI * x / segments;
				positions.emplace_back(std::cos(phi) * std::sin(theta), std::cos(theta), std::sin(phi) * std::sin(theta));
				if (x < segments && y < segments)
				{
					unsigned int a = y * (segments + 1) + x;
					unsigned int b = a + segments + 1;
					indices.insert(indices.end(), {a, a + 1, b, b, a + 1, b + 1});
				}
			}
		}

		unsigned int VBO, EBO;
		glGenVertexArrays(1, &sphereVAO);
		glGenBuffers(1, &VBO);
		glGenBuffers(1, &EBO);
		glBindVertexArray(sphereVAO);
		glBindBuffer(GL_ARRAY_BUFFER, VBO);
		glBufferData(GL_ARRAY_BUFFER, positions.size() * sizeof(glm::vec3), positions.data(), GL_STATIC_DRAW);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), (void*)0);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);
		indexCount = (unsigned int)indices.size();
	}

	glBindVertexArray(sphereVAO);
	glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, 0);
}

// process all input: query GLFW whether relevant keys are pressed/released this frame and react accordingly
// ---------------------------------------------------------------------------------------------------------
void processInput(GLFWwindow *window)
{
	if (sample_input::pressed[GLFW_KEY_SPACE])
		paused = !paused;
	if (sample_input::pressed[GLFW_KEY_P])
		showProbes = !showProbes;
	if (sample_input::pressed[GLFW_KEY_I])
		interpolate = !interpolate;
	for (int i = 1; i <= 3; ++i)
		if (sample_input::pressed[GLFW_KEY_0 + i])
			bands = i;

	if (sample_input::down[GLFW_KEY_W])
		camera.ProcessKeyboard(FORWARD, deltaTime);

	if (sample_input::down[GLFW_KEY_S])
		camera.ProcessKeyboard(BACKWARD, deltaTime);

	if (sample_input::down[GLFW_KEY_A])
		camera.ProcessKeyboard(LEFT, deltaTime);

	if (sample_input::down[GLFW_KEY_D])
		camera.ProcessKeyboard(RIGHT, deltaTime);

	if (sample_input::pressed[GLFW_KEY_F2])
	{
		const GLFWvidmode* mode = glfwGetVideoMode(glfwGetPrimaryMonitor());
		glfwSetWindowMonitor(window, glfwGetPrimaryMonitor(), 0, 0, mode->width, mode->height, mode->refreshRate);
	}

}

// glfw: whenever the mouse moves, this callback is called
// -------------------------------------------------------
void mouse_callback(GLFWwindow* window, double xpos, double ypos)
{
	if (firstMouse)
	{
		lastX = xpos;
		lastY = ypos;
		firstMouse = false;
	}

	float xoffset = xpos - lastX;
	float yoffset = lastY - ypos;
	// reversed since y-coordinates range from bottom to top
	lastX = xpos;
	lastY = ypos;

	camera.ProcessMouseMovement(xoffset, yoffset);
}

// glfw: whenever the mouse scroll wheel scrolls, this callback is called
// ----------------------------------------------------------------------
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset)
{
	camera.ProcessMouseScroll(yoffset);
}

// glfw: whenever the window size changed (by OS or user resize) this callback function executes
// ---------------------------------------------------------------------------------------------
void framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
	// make sure the viewport matches the new window dimensions; note that width and
	// height will be significantly larger than specified on retina displays.
	glViewport(0, 0, width, height);
}
