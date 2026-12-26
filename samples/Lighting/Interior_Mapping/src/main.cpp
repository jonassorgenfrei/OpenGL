/**
 * Interior Mapping
 * Two triangles describe the entire facade. Only the texture coordinates
 * inside each window depend on the depth of the virtual room.
 */
#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "stb_image.h"

#include "modules/shader_m.h"
#include "modules/camera.h"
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

void drawPlane();
unsigned int loadTexture(const char *path);

// settings
const unsigned int SCR_WIDTH = 1280;
const unsigned int SCR_HEIGHT = 720;

// camera
Camera camera(glm::vec3(0.0f, 0.0f, 5.25f));
bool firstMouse = true;
float lastX = SCR_WIDTH / 2.0;
float lastY = SCR_HEIGHT / 2.0;

// timing
float deltaTime = 0.0f; // time between current frame and last frame
float lastFrame = 0.0f; // time of last frame

// interior mapping
bool interiorMapping = true;
float roomDepth = 0.85f;
float rotation = glm::radians(-24.0f);
unsigned int quadVAO = 0;
unsigned int quadVBO = 0;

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
	GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "Interior Mapping", NULL, NULL);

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
		{"Left / Right", "Rotate facade"},
		{"I", "Toggle interior mapping / flat facade"},
		{"Q / E", "Decrease / increase room depth"}
	});

	// configure global OpenGL state
	// -----------------------------
	// We look into the rooms from the front of the facade.
	glEnable(GL_CULL_FACE);

	// build and compile shader program
	// --------------------------------
	Shader shader(FileSystem::getSamplePath("shader/interior.vert").c_str(),
				  FileSystem::getSamplePath("shader/interior.frag").c_str());

	// load textures
	// -------------
	unsigned int interior = loadTexture(FileSystem::getPath("content/images/interior.jpg").c_str());
	unsigned int wood = loadTexture(FileSystem::getPath("content/images/wood.png").c_str());

	shader.use();
	shader.setInt("interiorMap", 0);
	shader.setInt("woodMap", 1);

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

		glClearColor(0.10f, 0.14f, 0.19f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);

		glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom), (float)width / height, 0.1f, 100.0f);
		glm::mat4 model = glm::rotate(glm::mat4(1.0f), rotation, glm::vec3(0.0f, 1.0f, 0.0f));
		shader.use();
		shader.setMat4("projection", projection);
		shader.setMat4("view", camera.GetViewMatrix());
		// Draw the sky and ground first, then reuse the quad for the facade.
		shader.setBool("background", true);
		drawPlane();

		shader.setMat4("model", model);
		shader.setVec3("viewPos", camera.Position);
		shader.setBool("interiorMapping", interiorMapping);
		shader.setFloat("roomDepth", roomDepth);

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, interior);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, wood);
		shader.setBool("background", false);
		drawPlane();

		sample_help::render(0, {
			interiorMapping ? "Interior mapping: on" : "Interior mapping: off (flat facade)"
		});
		glfwSwapBuffers(window);
	}

	glDeleteVertexArrays(1, &quadVAO);
	glDeleteBuffers(1, &quadVBO);
	unsigned int textures[] = { interior, wood };
	glDeleteTextures(2, textures);
	glDeleteProgram(shader.ID);

	sample_help::shutdown();
	glfwTerminate();
	return 0;
}

// process input
// -------------
void processInput(GLFWwindow *window)
{
	sample_input::poll(window);
	if (sample_input::pressed[GLFW_KEY_I])
		interiorMapping = !interiorMapping;

	if (sample_input::down[GLFW_KEY_Q])
		roomDepth = glm::max(0.1f, roomDepth - deltaTime);
	if (sample_input::down[GLFW_KEY_E])
		roomDepth = glm::min(2.0f, roomDepth + deltaTime);

	if (sample_input::down[GLFW_KEY_LEFT])
		rotation = glm::max(glm::radians(-80.0f), rotation - deltaTime);
	if (sample_input::down[GLFW_KEY_RIGHT])
		rotation = glm::min(glm::radians(80.0f), rotation + deltaTime);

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
// Each unit in texture space covers one square room in object space.
// ----------------------------------------------------------------
void drawPlane()
{
	if (quadVAO == 0)
	{
		float quadVertices[] = {
			// positions          // texture coordinates
			-2.5f,  1.5f, 0.0f,    0.0f, 3.0f,
			-2.5f, -1.5f, 0.0f,    0.0f, 0.0f,
			 2.5f, -1.5f, 0.0f,    5.0f, 0.0f,
			-2.5f,  1.5f, 0.0f,    0.0f, 3.0f,
			 2.5f, -1.5f, 0.0f,    5.0f, 0.0f,
			 2.5f,  1.5f, 0.0f,    5.0f, 3.0f
		};

		glGenVertexArrays(1, &quadVAO);
		glGenBuffers(1, &quadVBO);
		glBindVertexArray(quadVAO);
		glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
		glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));
	}

	glBindVertexArray(quadVAO);
	glDrawArrays(GL_TRIANGLES, 0, 6);
	glBindVertexArray(0);
}

// utility function for loading a 2D texture from file
// ---------------------------------------------------
unsigned int loadTexture(char const *path)
{
	unsigned int textureID;
	glGenTextures(1, &textureID);

	int width, height, nrComponents;
	unsigned char *data = stbi_load(path, &width, &height, &nrComponents, 0);
	if (data)
	{
		GLenum internalFormat;
		GLenum dataFormat;
		if (nrComponents == 1) {
			internalFormat = dataFormat = GL_RED;
		}
		else if (nrComponents == 2) {
			internalFormat = dataFormat = GL_RG;
		}
		else if (nrComponents == 3) {
			internalFormat = dataFormat = GL_RGB;
		}
		else if (nrComponents == 4) {
			internalFormat = dataFormat = GL_RGBA;
		}

		glBindTexture(GL_TEXTURE_2D, textureID);
		// RGB rows in the interior atlas are not a multiple of four bytes.
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, dataFormat, GL_UNSIGNED_BYTE, data);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glGenerateMipmap(GL_TEXTURE_2D);

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, internalFormat == GL_RGBA ? GL_CLAMP_TO_EDGE : GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, internalFormat == GL_RGBA ? GL_CLAMP_TO_EDGE : GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

		stbi_image_free(data);
	}
	else
	{
		std::cout << "Texture failed to load at path: " << path << std::endl;
		stbi_image_free(data);
		glDeleteTextures(1, &textureID);
		return 0;
	}

	return textureID;
}
