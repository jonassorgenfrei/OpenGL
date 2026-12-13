/*
 *	Deferred Shading
 */

#define GLM_FORCE_SILENT_WARNINGS 1

#include <glad/glad.h>
#include <cmath>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "modules/shader_m.h"
#include "modules/camera.h"
#include "modules/model.h"
#include "modules/filesystem.h"
#include "modules/window.h"
#include "modules/help_overlay.h"

#include "deferred_gbuffer.h"

#include <iostream>

// callbacks
void framebuffer_size_callback(GLFWwindow* window, int width, int height);
void mouse_callback(GLFWwindow* window, double xpos, double ypos);
// current Mouse position
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset);
void processInput(GLFWwindow *window);
void renderQuad();
void renderCube();
void renderSphere();
void updateWindowTitle(GLFWwindow* window);

// settings
const unsigned int SCR_WIDTH = 800;
const unsigned int SCR_HEIGHT = 600;

// camera
Camera camera(glm::vec3(0.0f, 0.0f, 5.0f));
double lastX = SCR_WIDTH / 2.0;
double lastY = SCR_HEIGHT / 2.0;
bool firstMouse = true;

bool debug = false;
bool debugKeyPressed = false;
bool useLightVolumes = true;
bool implementationKeyPressed = false;
bool fullscreenKeyPressed = false;
int windowedX = 0, windowedY = 0;
int windowedWidth = SCR_WIDTH, windowedHeight = SCR_HEIGHT;

// timing
float deltaTime = 0.0f; // time between current frame and last frame
float lastFrame = 0.0f; // time of last frame

unsigned int sphereVAO = 0;
unsigned int sphereVBO = 0;
unsigned int sphereEBO = 0;
unsigned int indexCount = 0;
unsigned int cubeVAO = 0;
unsigned int cubeVBO = 0;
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
	// Resizable Window
	glfwWindowHint(GLFW_RESIZABLE, GL_TRUE);

#ifdef __APPLE__
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE); // uncomment this statement to fix compilation on OS X
#endif

	// glfw window creation
	// --------------------
	GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "Deferred Shading", NULL, NULL);
	/* creates and configures default framebuffer */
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
	glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

	// glad: load all OpenGL function pointers
	// ---------------------------------------
	if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
	{
		std::cout << "Failed to initialize GLAD" << std::endl;
		return -1;
	}

	icon(window);
	updateWindowTitle(window);
	sample_help::initialize(window, {
		{"Esc", "Exit sample"},
		{"F2", "Toggle fullscreen / windowed"},
		{"Alt + LMB", "Orbit camera"},
		{"Alt + MMB", "Pan camera"},
		{"Alt + RMB", "Dolly camera"},
		{"Mouse wheel", "Zoom camera"},
		{"D", "Toggle G-buffer debug view"},
		{"I", "Toggle fullscreen / light-volume lighting"}
	});

	// configure global OpenGL state
	// -----------------------------
	/* DEPTH BUFFER */
	glEnable(GL_DEPTH_TEST);


	// build and compile shader program(s)
	// ------------------------------------
	Shader gBufferShader(FileSystem::getSamplePath("shader/gBufferShader.vert").c_str(), FileSystem::getSamplePath("shader/gBufferShader.frag").c_str());
	Shader lightingPassShader(FileSystem::getSamplePath("shader/lightingPassShader.vert").c_str(), FileSystem::getSamplePath("shader/lightingPassShader.frag").c_str());
	Shader shaderLightBox(FileSystem::getSamplePath("shader/lightBox.vert").c_str(), FileSystem::getSamplePath("shader/lightBox.frag").c_str());
	Shader pointLightShader(FileSystem::getSamplePath("shader/pointLightShader.vert").c_str(), FileSystem::getSamplePath("shader/lightingPassShader.frag").c_str());
	Shader ambientLightShader(FileSystem::getSamplePath("shader/lightingPassShader.vert").c_str(), FileSystem::getSamplePath("shader/ambientLightShader.frag").c_str());
	Shader stencilTestShader(FileSystem::getSamplePath("shader/stencilTestShader.vert").c_str(), FileSystem::getSamplePath("shader/stencilTestShader.frag").c_str());

	// load models
	// -----------
	Model object(FileSystem::getPath("content/models/nanosuit/nanosuit.obj").c_str());
	std::vector<glm::vec3> objectPositions;
	objectPositions.push_back(glm::vec3(-3.0, -3.0, -3.0));
	objectPositions.push_back(glm::vec3(0.0, -3.0, -3.0));
	objectPositions.push_back(glm::vec3(3.0, -3.0, -3.0));
	objectPositions.push_back(glm::vec3(-3.0, -3.0, 0.0));
	objectPositions.push_back(glm::vec3(0.0, -3.0, 0.0));
	objectPositions.push_back(glm::vec3(3.0, -3.0, 0.0));
	objectPositions.push_back(glm::vec3(-3.0, -3.0, 3.0));
	objectPositions.push_back(glm::vec3(0.0, -3.0, 3.0));
	objectPositions.push_back(glm::vec3(3.0, -3.0, 3.0));
	// Both lighting implementations consume the same geometry and depth data.
	int renderWidth = 0, renderHeight = 0;
	glfwGetFramebufferSize(window, &renderWidth, &renderHeight);
	DeferredGBuffer gBuffer;
	if (!gBuffer.init(renderWidth, renderHeight)) {
		std::cout << "Failed to initialise G-buffer" << std::endl;
		gBuffer.destroy();
		sample_help::shutdown();
		glfwTerminate();
		return -1;
	}

	// lighting info
	// -------------
	const unsigned int NR_LIGHTS = 32;
	std::vector<glm::vec3> lightPositions;
	std::vector<glm::vec3> lightColors;
	srand(13);

	for (unsigned int i = 0; i < NR_LIGHTS; i++)
	{
		// calculate slightly random offsets
        float xPos = static_cast<float>(((rand() % 100) / 100.0) * 6.0 - 3.0);
        float yPos = static_cast<float>(((rand() % 100) / 100.0) * 6.0 - 4.0);
        float zPos = static_cast<float>(((rand() % 100) / 100.0) * 6.0 - 3.0);
        lightPositions.push_back(glm::vec3(xPos, yPos, zPos));
        // also calculate random color
        float rColor = static_cast<float>(((rand() % 100) / 200.0f) + 0.5); // between 0.5 and 1.)
        float gColor = static_cast<float>(((rand() % 100) / 200.0f) + 0.5); // between 0.5 and 1.)
        float bColor = static_cast<float>(((rand() % 100) / 200.0f) + 0.5); // between 0.5 and 1.)
        lightColors.push_back(glm::vec3(rColor, gColor, bColor));
	}

	// The same light data and fragment shader drive both implementations.
	const float linear = 0.7f;
	const float quadratic = 1.8f;
	const float ambientIntensity = 0.1f;
	const float specularPower = 16.0f;
	std::vector<float> lightRadii;
	for (const glm::vec3& color : lightColors) {
		float lightMax = std::fmaxf(std::fmaxf(color.r, color.g), color.b);
		lightRadii.push_back((-linear + std::sqrt(linear * linear
			- 4.0f * quadratic * (1.0f - (256.0f / 5.0f) * lightMax))) / (2.0f * quadratic));
	}
	for (Shader* shader : { &lightingPassShader, &pointLightShader }) {
		shader->use();
		shader->setInt("gPosition", 0);
		shader->setInt("gNormal", 1);
		shader->setInt("gAlbedoSpec", 2);
		shader->setFloat("specularPower", specularPower);
		shader->setFloat("ambientIntensity", ambientIntensity);
		for (unsigned int i = 0; i < NR_LIGHTS; ++i) {
			const std::string light = "lights[" + std::to_string(i) + "].";
			shader->setVec3(light + "Position", lightPositions[i]);
			shader->setVec3(light + "Color", lightColors[i]);
			shader->setFloat(light + "Linear", linear);
			shader->setFloat(light + "Quadratic", quadratic);
			shader->setFloat(light + "Radius", lightRadii[i]);
		}
	}
	lightingPassShader.use();
	lightingPassShader.setInt("lightIndex", -1);
	ambientLightShader.use();
	ambientLightShader.setInt("gAlbedoSpec", 2);
	ambientLightShader.setFloat("ambientIntensity", ambientIntensity);
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

	// render loop
	// -----------
	while (!glfwWindowShouldClose(window))
	{
		glfwPollEvents();
		processInput(window);

		auto currentFrame = static_cast<float>(glfwGetTime());
		deltaTime = currentFrame - lastFrame;
		lastFrame = currentFrame;

		int width = 0, height = 0;
		glfwGetFramebufferSize(window, &width, &height);
		if (width <= 0 || height <= 0) {
			glfwWaitEventsTimeout(0.1); // No rendering or allocations while minimized.
			continue;
		}
		if (width != renderWidth || height != renderHeight) {
			if (!gBuffer.resize(width, height)) {
				glfwSetWindowShouldClose(window, true);
				continue;
			}
			renderWidth = width;
			renderHeight = height;
		}
		glViewport(0, 0, renderWidth, renderHeight);

		// Establish geometry state independently of the previous lighting path.
		glEnable(GL_DEPTH_TEST);
		glDepthMask(GL_TRUE);
		glDisable(GL_STENCIL_TEST);
		glStencilMask(0xFF);
		glDisable(GL_BLEND);
		glEnable(GL_CULL_FACE);
		glCullFace(GL_BACK);
		glFrontFace(GL_CCW);

		// 1. geometry pass, shared by both implementations.
		gBuffer.startFrame();
		gBuffer.bindForGeomPass();
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom), (float)renderWidth / (float)renderHeight, 0.1f, 100.0f);
		glm::mat4 view = camera.GetViewMatrix();
		glm::mat4 model(1.0);
		gBufferShader.use();
		gBufferShader.setMat4("projection", projection);
		gBufferShader.setMat4("view", view);
		//For each object
		for (unsigned int i = 0; i < objectPositions.size(); i++) {
			model = glm::mat4(1.0);
			model = glm::translate(model, objectPositions[i]);
			model = glm::scale(model, glm::vec3(0.25f));
			gBufferShader.setMat4("model", model);
			object.Draw(gBufferShader);
		}
		// Lighting reads geometry depth but never changes it.
		glDepthMask(GL_FALSE);
		glDisable(GL_DEPTH_TEST);
		gBuffer.bindForLightPass();
		// 2. lighting pass: use the G-buffer to calculate the scene's lighting.
		if (!useLightVolumes) {

			//learnOpenGL.com
			/*
			 * This straightforward implementation evaluates every light in one
			 * fullscreen pass. It is simple, but performs work for lights that do
			 * not influence the current pixel.
			 */
			// render 2D screen-filled quad & execute an exp. lighting fs on each pixel
			lightingPassShader.use();

			lightingPassShader.setVec3("viewPos", camera.Position);
			renderQuad();

		}
		else {
			//OpenGLDev

			/*
			 * We need stencil to be enabled in the stencil pass to get the stencil
			 * buffer updated and we also need it in the light pass because we render light
			 * only if the stencil passes.
			 */
			glEnable(GL_STENCIL_TEST); // enable stencil test


			// Each sphere evaluates one light using the same BRDF as the fullscreen pass.

			/*
			 * A simple front-face-only light volume disappears when the camera enters
			 * the sphere. Rendering both faces would apply additive lighting twice.
			 * The stencil pass below instead identifies the visible pixels inside each
			 * light volume before the corresponding point-light pass.
			 */

			// For POINT LIGHTS
			pointLightShader.use();
			pointLightShader.setMat4("projection", projection);
			pointLightShader.setMat4("view", view);
			pointLightShader.setVec3("viewPos", camera.Position);


			stencilTestShader.use();
			stencilTestShader.setMat4("projection", projection);
			stencilTestShader.setMat4("view", view);

			// Render bounding sphere for each point light
			for (unsigned int i = 0; i < lightPositions.size(); i++) {

				/* Setup Point Light Volume */
				model = glm::mat4(1.0);
				model = glm::translate(model, lightPositions[i]);
				// Enclose the analytical sphere despite the proxy's flat triangles.
				// The fragment shader still applies the exact shared radius cutoff.
				model = glm::scale(model, glm::vec3(lightRadii[i] * 1.01f));


				// 2.5 Begin the stencil pass.
				stencilTestShader.use();
				// Disable color/depth write and enable stencil
				gBuffer.bindForStencilPass(); // only bind stencil buffer
				glEnable(GL_DEPTH_TEST);

				glDisable(GL_CULL_FACE); // disable culling because we want to process both, the front and the
										// back faces on each polygon

				glClear(GL_STENCIL_BUFFER_BIT); // clear stencil buffer

				// Always pass the stencil test; only the depth test determines updates.
				glStencilFunc(GL_ALWAYS, 0, 0);

				glStencilOpSeparate(GL_BACK, GL_KEEP, GL_INCR_WRAP, GL_KEEP);
				glStencilOpSeparate(GL_FRONT, GL_KEEP, GL_DECR_WRAP, GL_KEEP);
				stencilTestShader.setMat4("model", model);
				renderSphere(); // render bounding sphere based on the light params


				// END Stencil Pass

				// Clear and rebuild stencil for every light. Reusing values would make it
				// impossible to tell which overlapping light volume marked a pixel.

				gBuffer.bindForLightPass(); // setup GBuffer
				pointLightShader.use();

				glStencilFunc(GL_NOTEQUAL, 0, 0xFF); // set up stencil
				// test to pass, when the stencil value is not equal to zero

				glDisable(GL_DEPTH_TEST); // the stencil test already limits affected pixels
				/* Blending for both light types, each light source handled by its own
				   draw call.
				   Blending combines a source color (fragment shader) with the
				   destination color already stored in the framebuffer.
				 */
				glEnable(GL_BLEND); // Enable Blending
				glBlendEquation(GL_FUNC_ADD); // GPU will simply add the source and the destination
				glBlendFunc(GL_ONE, GL_ONE); // true addition
				/*
					Res: 1 * src + 1 * dst
				 */

				glEnable(GL_CULL_FACE); // enable culling of the front face polygons
				glCullFace(GL_FRONT); // because the camera may be inside the light volume
				// and if we do back face culling as normally we will not see the light until we exit its
				// volume

				// Render bounding sphere as usual
				pointLightShader.setMat4("model", model);
				pointLightShader.setInt("lightIndex", static_cast<int>(i));
				renderSphere(); // Render bounding sphere for each point light
				glCullFace(GL_BACK);

				glDisable(GL_BLEND);
			}

			// Add the same unattenuated ambient term once, after all point lights.
			glDisable(GL_STENCIL_TEST);
			glDisable(GL_DEPTH_TEST);
			gBuffer.bindForLightPass();
			ambientLightShader.use();
			glEnable(GL_BLEND);
			glBlendEquation(GL_FUNC_ADD);
			glBlendFunc(GL_ONE, GL_ONE);
			renderQuad();
			glDisable(GL_BLEND);
		}

		// Draw markers using the original geometry depth, then present only color.
		// This avoids depth blits between incompatible framebuffer formats.
		gBuffer.bindForLightPass();
		glDisable(GL_STENCIL_TEST);
		glDisable(GL_BLEND);
		glEnable(GL_CULL_FACE);
		glCullFace(GL_BACK);
		glDepthMask(GL_TRUE);
		glEnable(GL_DEPTH_TEST);
		shaderLightBox.use();
		shaderLightBox.setMat4("projection", projection);
		shaderLightBox.setMat4("view", view);
		for (unsigned int i = 0; i < lightPositions.size(); i++) {
			model = glm::mat4(1.0);
			model = glm::translate(model, lightPositions[i]);
			model = glm::scale(model, glm::vec3(0.125f));
			shaderLightBox.setMat4("model", model);
			shaderLightBox.setVec3("lightColor", lightColors[i]);
			renderCube();
		}

		gBuffer.bindForFinalPass();
		if (!debug) {
			glBlitFramebuffer(0, 0, renderWidth, renderHeight,
				0, 0, renderWidth, renderHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		}
		else {
			glClear(GL_COLOR_BUFFER_BIT);
			const int halfWidth = renderWidth / 2;
			const int halfHeight = renderHeight / 2;
			gBuffer.setReadBuffer(DeferredGBuffer::GBUFFER_TEXTURE_TYPE_POSITION);
			glBlitFramebuffer(0, 0, renderWidth, renderHeight,
				0, 0, halfWidth, halfHeight, GL_COLOR_BUFFER_BIT, GL_LINEAR);
			gBuffer.setReadBuffer(DeferredGBuffer::GBUFFER_TEXTURE_TYPE_ALBEDOSPEC);
			glBlitFramebuffer(0, 0, renderWidth, renderHeight,
				0, halfHeight, halfWidth, renderHeight, GL_COLOR_BUFFER_BIT, GL_LINEAR);
			gBuffer.setReadBuffer(DeferredGBuffer::GBUFFER_TEXTURE_TYPE_NORMAL);
			glBlitFramebuffer(0, 0, renderWidth, renderHeight,
				halfWidth, halfHeight, renderWidth, renderHeight, GL_COLOR_BUFFER_BIT, GL_LINEAR);
			gBuffer.setReadBuffer(DeferredGBuffer::GBUFFER_TEXTURE_TYPE_TEXCOORD);
			glBlitFramebuffer(0, 0, renderWidth, renderHeight,
				halfWidth, 0, renderWidth, halfHeight, GL_COLOR_BUFFER_BIT, GL_LINEAR);
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		// glfw: swap buffers and poll IO events (keys pressed/released, mouse moved etc.)
		// -------------------------------------------------------------------------------
		sample_help::render();
		glfwSwapBuffers(window);
	}

	glDeleteVertexArrays(1, &sphereVAO);
	glDeleteBuffers(1, &sphereVBO);
	glDeleteBuffers(1, &sphereEBO);
	glDeleteVertexArrays(1, &cubeVAO);
	glDeleteBuffers(1, &cubeVBO);
	glDeleteVertexArrays(1, &quadVAO);
	glDeleteBuffers(1, &quadVBO);
	gBuffer.destroy();

	// glfw: terminate, clearing all previously allocated GLFW resources.
	// ------------------------------------------------------------------
	sample_help::shutdown();
	glfwTerminate();
	return 0;
}

// renderSphere() renders a 1x1 3D sphere in NDC.
// -------------------------------------------------
void renderSphere()
{
	// initialize (if necessary)
	if (sphereVAO == 0)
	{
		glGenVertexArrays(1, &sphereVAO);

		glGenBuffers(1, &sphereVBO);
		glGenBuffers(1, &sphereEBO);

		std::vector<glm::vec3> positions;
		std::vector<glm::vec2> uv;
		std::vector<glm::vec3> normals;
		std::vector<unsigned int> indices;

		const unsigned int X_SEGMENTS = 64;
		const unsigned int Y_SEGMENTS = 64;
		const float PI = 3.14159265359f;
		for (unsigned int y = 0; y <= Y_SEGMENTS; ++y)
		{
			for (unsigned int x = 0; x <= X_SEGMENTS; ++x)
			{
				float xSegment = (float)x / (float)X_SEGMENTS;
				float ySegment = (float)y / (float)Y_SEGMENTS;
				float xPos = std::cos(xSegment * 2.0f * PI) * std::sin(ySegment * PI);
				float yPos = std::cos(ySegment * PI);
				float zPos = std::sin(xSegment * 2.0f * PI) * std::sin(ySegment * PI);

				positions.push_back(glm::vec3(xPos, yPos, zPos));
				uv.push_back(glm::vec2(xSegment, ySegment));
				normals.push_back(glm::vec3(xPos, yPos, zPos));
			}
		}

		// Use outward-facing triangles without strip connectors. Connectors between
		// latitude rows can overlap the sphere and accumulate a light twice.
		for (unsigned int y = 0; y < Y_SEGMENTS; ++y) {
			for (unsigned int x = 0; x < X_SEGMENTS; ++x) {
				unsigned int topLeft = y * (X_SEGMENTS + 1) + x;
				unsigned int bottomLeft = (y + 1) * (X_SEGMENTS + 1) + x;
				indices.insert(indices.end(), {
					topLeft, topLeft + 1, bottomLeft,
					topLeft + 1, bottomLeft + 1, bottomLeft
				});
			}
		}
		indexCount = (unsigned int)indices.size();

		std::vector<float> data;
		for (int i = 0; i < positions.size(); ++i)
		{
			data.push_back(positions[i].x);
			data.push_back(positions[i].y);
			data.push_back(positions[i].z);
			if (uv.size() > 0)
			{
				data.push_back(uv[i].x);
				data.push_back(uv[i].y);
			}
			if (normals.size() > 0)
			{
				data.push_back(normals[i].x);
				data.push_back(normals[i].y);
				data.push_back(normals[i].z);
			}
		}
		glBindVertexArray(sphereVAO);
		glBindBuffer(GL_ARRAY_BUFFER, sphereVBO);
		glBufferData(GL_ARRAY_BUFFER, data.size() * sizeof(float), &data[0], GL_STATIC_DRAW);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sphereEBO);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), &indices[0], GL_STATIC_DRAW);
		GLsizei stride = (3 + 2 + 3) * sizeof(float);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)0);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, (void*)(5 * sizeof(float)));
	}
	// render Cube
	glBindVertexArray(sphereVAO);
	glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, 0);
	glBindVertexArray(0);
}

// renderCube() renders a 1x1 3D cube in NDC.
// -------------------------------------------------
void renderCube()
{
	// initialize (if necessary)
	if (cubeVAO == 0)
	{
		float vertices[] = {
			// back face
			-1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 0.0f, 0.0f, // bottom-left
			 1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 1.0f, 1.0f, // top-right
			 1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 1.0f, 0.0f, // bottom-right
			 1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 1.0f, 1.0f, // top-right
			-1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 0.0f, 0.0f, // bottom-left
			-1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 0.0f, 1.0f, // top-left
			// front face
			-1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, // bottom-left
			 1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 1.0f, 0.0f, // bottom-right
			 1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 1.0f, 1.0f, // top-right
			 1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 1.0f, 1.0f, // top-right
			-1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 1.0f, // top-left
			-1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, // bottom-left
			// left face
			-1.0f,  1.0f,  1.0f, -1.0f,  0.0f,  0.0f, 1.0f, 0.0f, // top-right
			-1.0f,  1.0f, -1.0f, -1.0f,  0.0f,  0.0f, 1.0f, 1.0f, // top-left
			-1.0f, -1.0f, -1.0f, -1.0f,  0.0f,  0.0f, 0.0f, 1.0f, // bottom-left
			-1.0f, -1.0f, -1.0f, -1.0f,  0.0f,  0.0f, 0.0f, 1.0f, // bottom-left
			-1.0f, -1.0f,  1.0f, -1.0f,  0.0f,  0.0f, 0.0f, 0.0f, // bottom-right
			-1.0f,  1.0f,  1.0f, -1.0f,  0.0f,  0.0f, 1.0f, 0.0f, // top-right
			// right face
			 1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f, 1.0f, 0.0f, // top-left
			 1.0f, -1.0f, -1.0f,  1.0f,  0.0f,  0.0f, 0.0f, 1.0f, // bottom-right
			 1.0f,  1.0f, -1.0f,  1.0f,  0.0f,  0.0f, 1.0f, 1.0f, // top-right
			 1.0f, -1.0f, -1.0f,  1.0f,  0.0f,  0.0f, 0.0f, 1.0f, // bottom-right
			 1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f, 1.0f, 0.0f, // top-left
			 1.0f, -1.0f,  1.0f,  1.0f,  0.0f,  0.0f, 0.0f, 0.0f, // bottom-left
			// bottom face
			-1.0f, -1.0f, -1.0f,  0.0f, -1.0f,  0.0f, 0.0f, 1.0f, // top-right
			 1.0f, -1.0f, -1.0f,  0.0f, -1.0f,  0.0f, 1.0f, 1.0f, // top-left
			 1.0f, -1.0f,  1.0f,  0.0f, -1.0f,  0.0f, 1.0f, 0.0f, // bottom-left
			 1.0f, -1.0f,  1.0f,  0.0f, -1.0f,  0.0f, 1.0f, 0.0f, // bottom-left
			-1.0f, -1.0f,  1.0f,  0.0f, -1.0f,  0.0f, 0.0f, 0.0f, // bottom-right
			-1.0f, -1.0f, -1.0f,  0.0f, -1.0f,  0.0f, 0.0f, 1.0f, // top-right
			// top face
			-1.0f,  1.0f, -1.0f,  0.0f,  1.0f,  0.0f, 0.0f, 1.0f, // top-left
			 1.0f,  1.0f , 1.0f,  0.0f,  1.0f,  0.0f, 1.0f, 0.0f, // bottom-right
			 1.0f,  1.0f, -1.0f,  0.0f,  1.0f,  0.0f, 1.0f, 1.0f, // top-right
			 1.0f,  1.0f,  1.0f,  0.0f,  1.0f,  0.0f, 1.0f, 0.0f, // bottom-right
			-1.0f,  1.0f, -1.0f,  0.0f,  1.0f,  0.0f, 0.0f, 1.0f, // top-left
			-1.0f,  1.0f,  1.0f,  0.0f,  1.0f,  0.0f, 0.0f, 0.0f  // bottom-left
		};
		glGenVertexArrays(1, &cubeVAO);
		glGenBuffers(1, &cubeVBO);
		// fill buffer
		glBindBuffer(GL_ARRAY_BUFFER, cubeVBO);
		glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
		// link vertex attributes
		glBindVertexArray(cubeVAO);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glBindVertexArray(0);
	}
	// render Cube
	glBindVertexArray(cubeVAO);
	glDrawArrays(GL_TRIANGLES, 0, 36);
	glBindVertexArray(0);
}

// renderQuad() renders a 1x1 XY quad in NDC
// -----------------------------------------
void renderQuad()
{
	if (quadVAO == 0)
	{
		float quadVertices[] = {
			// positions        // texture Coords
			-1.0f,  1.0f, 0.0f, 0.0f, 1.0f,
			-1.0f, -1.0f, 0.0f, 0.0f, 0.0f,
			 1.0f,  1.0f, 0.0f, 1.0f, 1.0f,
			 1.0f, -1.0f, 0.0f, 1.0f, 0.0f,
		};
		// setup plane VAO
		glGenVertexArrays(1, &quadVAO);
		glGenBuffers(1, &quadVBO);
		glBindVertexArray(quadVAO);
		glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
		glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), &quadVertices, GL_STATIC_DRAW);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));
	}
	glBindVertexArray(quadVAO);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glBindVertexArray(0);
}


void updateWindowTitle(GLFWwindow* window)
{
	glfwSetWindowTitle(window, useLightVolumes
		? "Deferred Shading - Light volumes (I to switch)"
		: "Deferred Shading - Fullscreen lighting (I to switch)");
}

// process all input: query GLFW whether relevant keys are pressed/released this frame and react accordingly
// ---------------------------------------------------------------------------------------------------------
void processInput(GLFWwindow *window)
{

	if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
		glfwSetWindowShouldClose(window, true);

	const bool fullscreenDown = glfwGetKey(window, GLFW_KEY_F2) == GLFW_PRESS;
	if (fullscreenDown && !fullscreenKeyPressed) {
		if (glfwGetWindowMonitor(window)) {
			glfwSetWindowMonitor(window, nullptr, windowedX, windowedY,
				windowedWidth, windowedHeight, GLFW_DONT_CARE);
		}
		else {
			GLFWmonitor* monitor = glfwGetPrimaryMonitor();
			const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
			if (mode) {
				glfwGetWindowPos(window, &windowedX, &windowedY);
				glfwGetWindowSize(window, &windowedWidth, &windowedHeight);
				glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
			}
		}
	}
	fullscreenKeyPressed = fullscreenDown;
	if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS && !debugKeyPressed)
	{
		debug = !debug;
		debugKeyPressed = true;
	}
	if (glfwGetKey(window, GLFW_KEY_D) == GLFW_RELEASE)
	{
		debugKeyPressed = false;
	}

	if (glfwGetKey(window, GLFW_KEY_I) == GLFW_PRESS && !implementationKeyPressed)
	{
		useLightVolumes = !useLightVolumes;
		updateWindowTitle(window);
		implementationKeyPressed = true;
	}
	if (glfwGetKey(window, GLFW_KEY_I) == GLFW_RELEASE)
	{
		implementationKeyPressed = false;
	}
}

// glfw: whenever the mouse moves, this callback is called
// -------------------------------------------------------
void mouse_callback(GLFWwindow* window, double xpos, double ypos)
{
	//Rotation
	if (glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS &&
		glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) {
		if (firstMouse)
		{
			lastX = xpos;
			lastY = ypos;
			firstMouse = false;
		}

		double xoffset = xpos - lastX;
		double yoffset = lastY - ypos;
		// reversed since y-coordinates range from bottom to top
		lastX = xpos;
		lastY = ypos;

		camera.rotate((float)xoffset, (float)yoffset);
	}

	//Moving
	if (glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS &&
		glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS) {
		if (firstMouse)
		{
			lastX = xpos;
			lastY = ypos;
			firstMouse = false;
		}

		double xoffset = xpos - lastX;
		double yoffset = lastY - ypos;
		// reversed since y-coordinates range from bottom to top
		lastX = xpos;
		lastY = ypos;

		//camera.ProcessMouseMovement(xoffset, yoffset);
		if (xoffset > 0) {
			camera.translate(LEFT, (float)xoffset*0.05f);
		}
		else {
			camera.translate(RIGHT, (float)xoffset*-0.05f);
		}

		if (yoffset > 0) {
			camera.translate(DOWN, (float)yoffset*0.05f);
		}
		else {
			camera.translate(UP, (float)yoffset*-0.05f);
		}
	}

	//Zoom
	if (glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS &&
		glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) {
		if (firstMouse)
		{
			lastX = xpos;
			//lastY = ypos;
			firstMouse = false;
		}

		double xoffset = xpos - lastX;
		//float yoffset = lastY - ypos;
		// reversed since y-coordinates range from bottom to top
		lastX = xpos;
		//lastY = ypos;

		//camera.ProcessMouseMovement(xoffset, yoffset);
		if (xoffset > 0.0) {
			camera.translate(FORWARD, (float)xoffset*0.05f);
		}
		else {
			camera.translate(BACKWARD, (float)xoffset*-0.05f);
		}
	}

	if ((	glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_RELEASE ||
			glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_RELEASE) &&
		(	glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_RELEASE ||
			glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_RELEASE) &&
		(	glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_RELEASE ||
				glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_RELEASE)) {
		firstMouse = true;
	}

}

// glfw: whenever the mouse scroll wheel scrolls, this callback is called
// ----------------------------------------------------------------------
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset)
{
	(void)window;
	(void)xoffset;
	camera.ProcessMouseScroll((float)yoffset);
}

// glfw: whenever the window size changed (by OS or user resize) this callback function executes
// ---------------------------------------------------------------------------------------------
void framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
	// make sure the viewport matches the new window dimensions; note that width and
	// height will be significantly larger than specified on retina displays.
	(void)window;
	glViewport(0, 0, width, height);
}
