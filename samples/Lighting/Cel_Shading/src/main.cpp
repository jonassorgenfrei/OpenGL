/**
 * Cel Shading (Toon Shading)
 */
#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "modules/shader_m.h"
#include "modules/camera.h"
#include "modules/model.h"
#include "modules/sample_input.h"
#include "modules/filesystem.h"
#include "modules/window.h"
#include "modules/help_overlay.h"

#include <iostream>

// callbacks
void framebuffer_size_callback(GLFWwindow* window, int width, int height);
void mouse_callback(GLFWwindow* window, double xpos, double ypos);
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset);
void processInput(GLFWwindow *window);

// settings
const unsigned int SCR_WIDTH = 800;
const unsigned int SCR_HEIGHT = 600;

// camera
Camera camera(glm::vec3(0.0f, 0.0f, 5.2f));
bool firstMouse = true;
float lastX = SCR_WIDTH / 2.0;
float lastY = SCR_HEIGHT / 2.0;

// timing
float deltaTime = 0.0f; // time between current frame and last frame
float lastFrame = 0.0f; // time of last frame

// cel shading
bool colorSet = true;
bool outline = true;
float rotation = 0.0f;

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
	GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "Cel Shading", NULL, NULL);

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
		{"Mouse / wheel", "Look around / zoom"},
		{"Left / Right", "Rotate model"},
		{"C", "Toggle discrete color set"},
		{"O", "Toggle outline"}
	});

	// configure global OpenGL state
	// -----------------------------
	glEnable(GL_DEPTH_TEST);

	// build and compile our shader program
	// ------------------------------------
	Shader celShader(FileSystem::getSamplePath("shader/cel.vert").c_str(), FileSystem::getSamplePath("shader/cel.frag").c_str());
	Model bunny(FileSystem::getPath("content/models/rabbit/bunny.obj").c_str());

	// 1. Color set
	// Each texel stores one ink color, from shadow to direct light.
	// The lighting calculation supplies the texture coordinate, so the
	// bunny needs smooth normals but no texture coordinates.
	const unsigned char colors[][3] = {
		{  72,  37,  74 },
		{ 173,  56,  68 },
		{ 241, 113,  61 },
		{ 255, 207, 114 }
	};

	unsigned int colorTexture;
	glGenTextures(1, &colorTexture);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_1D, colorTexture);
	glTexImage1D(GL_TEXTURE_1D, 0, GL_RGB8, sizeof(colors) / sizeof(colors[0]), 0, GL_RGB, GL_UNSIGNED_BYTE, colors);
	// At full intensity (1.0), keep the brightest color instead of wrapping to the first.
	glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);

	celShader.use();
	celShader.setInt("colorSet", 0);
	celShader.setVec3("lightDir", -0.5f, 0.8f, 0.6f);

	// render loop
	// -----------
	while (!glfwWindowShouldClose(window))
	{
		float currentFrame = static_cast<float>(glfwGetTime());
		deltaTime = currentFrame - lastFrame;
		lastFrame = currentFrame;
		processInput(window);

		int width, height;
		glfwGetFramebufferSize(window, &width, &height);
		if (width == 0 || height == 0)
		{
			glfwWaitEvents();
			continue;
		}

		glClearColor(0.94f, 0.91f, 0.84f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom), (float)width / height, 0.1f, 100.0f);
		glm::mat4 model = glm::rotate(glm::mat4(1.0f), rotation, glm::vec3(0.0f, 1.0f, 0.0f));
		// Center the bunny on the rotation axis before rotating it.
		model = glm::translate(model, glm::vec3(0.34f, -1.2f, 0.0f));

		celShader.use();
		celShader.setMat4("projection", projection);
		celShader.setMat4("view", camera.GetViewMatrix());
		celShader.setMat4("model", model);

		// Nearest filtering selects exactly one color. Press C to see how
		// linear filtering blends neighboring colors under the same light.
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_1D, colorTexture);
		int filter = colorSet ? GL_NEAREST : GL_LINEAR;
		glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, filter);
		glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MAG_FILTER, filter);
		glEnable(GL_CULL_FACE);
		glCullFace(GL_BACK);
		celShader.setBool("outline", false);
		bunny.Draw(celShader);

		// 2. Outline
		// Keep the first pass in the depth buffer. Most of the enlarged
		// back faces are hidden behind the bunny. Only the parts extending
		// past its silhouette (e.g. around the ears) remain visible.
		if (outline)
		{
			glCullFace(GL_FRONT);
			celShader.setBool("outline", true);
			bunny.Draw(celShader);
			glCullFace(GL_BACK);
		}
		glDisable(GL_CULL_FACE);

		sample_help::render(0, {
			colorSet ? "Color set: discrete" : "Color set: interpolated",
			outline ? "Outline: on" : "Outline: off"
		});
		glfwSwapBuffers(window);
	}

	glDeleteTextures(1, &colorTexture);
	glDeleteProgram(celShader.ID);
	sample_help::shutdown();
	glfwTerminate();
	return 0;
}

// process input
// -------------
void processInput(GLFWwindow *window)
{
	sample_input::poll(window);
	if (sample_input::pressed[GLFW_KEY_C])
		colorSet = !colorSet;
	if (sample_input::pressed[GLFW_KEY_O])
		outline = !outline;

	if (sample_input::down[GLFW_KEY_LEFT])
		rotation -= deltaTime;
	if (sample_input::down[GLFW_KEY_RIGHT])
		rotation += deltaTime;

	if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
		camera.ProcessKeyboard(FORWARD, deltaTime);

	if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
		camera.ProcessKeyboard(BACKWARD, deltaTime);

	if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
		camera.ProcessKeyboard(LEFT, deltaTime);

	if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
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
