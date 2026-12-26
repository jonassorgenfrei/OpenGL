/* Horizon-Based Ambient Occlusion (HBAO and HBAO+) */

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include "stb_image.h"

#include "modules/shader_m.h"
#include "modules/camera.h"
#include "modules/model.h"
#include "modules/filesystem.h"
#include "modules/window.h"
#include "modules/help_overlay.h"

#include <iostream>
#include <cmath>
#include <random>
#include <algorithm>
#include <vector>
#include <iomanip>
#include <sstream>
#include "gBuffer.h"

// callbacks
void framebuffer_size_callback(GLFWwindow* window, int width, int height);
void mouse_callback(GLFWwindow* window, double xpos, double ypos);
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset);
void processInput(GLFWwindow *window);
/* DRAW */
void drawScene(Shader shader);
void renderQuad();
void renderCube();

// settings
const unsigned int SCR_WIDTH = 1280;
const unsigned int SCR_HEIGHT = 720;
// Render targets follow framebuffer pixels, which can differ from window size on high-DPI displays.
int framebufferWidth = SCR_WIDTH, framebufferHeight = SCR_HEIGHT;
int windowedX = 0, windowedY = 0;
int windowedWidth = SCR_WIDTH, windowedHeight = SCR_HEIGHT;
bool fullscreenKeyPressed = false;

int lightingMode = 0;

bool a_pressed = false;

bool debug = false;
bool blur = true;
bool halfResolution = true, jitter = true, bias = true, distanceWeight = true;
bool usePlus = false;
float radius = 1.0f;

// camera
Camera camera(glm::vec3(0.0f, 8.0f, 8.0f));


float lastX = SCR_WIDTH / 2.0;
float lastY = SCR_HEIGHT / 2.0;
bool firstMouse = true;

// model
Model nanosuit;

// timing
float deltaTime = 0.0f; // time between current frame and last frame
float lastFrame = 0.0f; // time of last frame

std::vector<std::string> statusLines(GLFWwindow* window)
{
    auto number = [](float value, int precision = 3) {
        std::ostringstream text;
        text << std::fixed << std::setprecision(precision) << value;
        return text.str();
    };
    const char* lightingModes[] = {"Lit + AO", "Lit without AO", "AO only"};
    return {
        usePlus ? "I: HBAO+ (4 x 4 deinterleaving)" : "I: HBAO (horizon search)",
        std::string("F2: ") + (glfwGetWindowMonitor(window) ? "Fullscreen" : "Windowed")
            + " | framebuffer: " + std::to_string(framebufferWidth) + " x " + std::to_string(framebufferHeight),
        "Q/E: radius " + number(radius) + " | FOV: " + number(camera.Zoom, 1) + " deg",
        std::string("B: blur ") + (blur ? "ON" : "OFF") + " | D: AO view " + (debug ? "ON" : "OFF")
            + " | A: " + lightingModes[lightingMode],
        std::string("F: bias ") + (bias ? "5 deg" : "OFF") + " | W: distance weighting " + (distanceWeight ? "ON" : "OFF"),
        usePlus ? "Full resolution | fixed directions" :
            std::string("R: ") + (halfResolution ? "Half resolution" : "Full resolution") + " | J: jitter " + (jitter ? "ON" : "OFF"),
        usePlus ? "8 directions x 4 samples per pixel" : "8 directions x 8 steps per pixel"
    };
}

int main()
{
    // glfw: initialize and configure
    // ------------------------------
    if (!glfwInit())
    {
        std::cout << "Failed to initialize GLFW" << std::endl;
        return -1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
#ifdef __APPLE__
    // A core-profile context on macOS requires forward compatibility.
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
    // glfw window creation
    // --------------------
    /* creates and configures default framebuffer */
    GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "HBAO", nullptr, nullptr);
    if (!window)
    {
        std::cout << "Failed to create GLFW window" << std::endl;
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(window);
    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
    glfwSetCursorPosCallback(window, mouse_callback);
    glfwSetScrollCallback(window, scroll_callback);
    // Keep the mouse cursor visible for the Alt + mouse camera controls.
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

    // glad: load all OpenGL function pointers
    // ---------------------------------------
    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
    {
        std::cout << "Failed to initialize GLAD" << std::endl;
        glfwTerminate();
        return -1;
    }

    icon(window);
    sample_help::initialize(window, {
        {"Esc", "Exit sample"},
        {"F2", "Toggle fullscreen / windowed"},
        {"Alt + LMB", "Orbit camera"},
        {"Alt + MMB", "Pan camera"},
        {"Alt + RMB", "Dolly camera"},
        {"Mouse wheel", "Zoom camera"},
        {"I", "Cycle HBAO implementation"},
        {"R", "Toggle half / full resolution (HBAO)"},
        {"J", "Toggle direction jitter (HBAO)"},
        {"F", "Toggle angle bias"},
        {"W", "Toggle distance weighting"},
        {"A", "Cycle lighting: AO / no AO / AO only"},
        {"B", "Toggle blur"},
        {"D", "Toggle grayscale AO view"},
        {"Q / E", "Adjust occlusion radius"}
    });
    // configure global OpenGL state
    // -----------------------------
    /* DEPTH BUFFER */
    glEnable(GL_DEPTH_TEST);
    glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
    glViewport(0, 0, framebufferWidth, framebufferHeight);

    // build and compile our shader program
    // ------------------------------------
    auto shader = [](const char* vertex, const char* fragment) {
        return Shader(FileSystem::getSamplePath(vertex).c_str(), FileSystem::getSamplePath(fragment).c_str());
    };
    Shader geometry = shader("shader/gBufferShader.vert", "shader/gBufferShader.frag");
    Shader hbao = shader("shader/hbao.vert", "shader/hbao.frag");
    Shader deinterleave = shader("shader/hbao.vert", "shader/hbao_deinterleave.frag");
    Shader hbaoPlus = shader("shader/hbao.vert", "shader/hbao_plus.frag");
    Shader reinterleave = shader("shader/hbao.vert", "shader/hbao_reinterleave.frag");
    Shader blurShader = shader("shader/hbao.vert", "shader/hbao_blur.frag");
    Shader lighting = shader("shader/hbao.vert", "shader/hbao_lighting.frag");
    Shader debugShader = shader("shader/hbao.vert", "shader/hbao_debug.frag");

    // load models
    // -----------
    nanosuit = Model(FileSystem::getPath("content/models/nanosuit/nanosuit.obj").c_str());

    // configure g-buffer and ambient occlusion framebuffers
    // ----------------------------------------------------
    int renderWidth = std::max(framebufferWidth, 1);
    int renderHeight = std::max(framebufferHeight, 1);
    HBAOGBuffer gBuffer;
    if (!gBuffer.initialize(renderWidth, renderHeight))
    {
        gBuffer.release();
        sample_help::shutdown();
        glfwTerminate();
        return -1;
    }

    // Shader configuration
    // --------------------
    lighting.use();
    lighting.setInt("gPosition", 0);
    lighting.setInt("gNormal", 1);
    lighting.setInt("hbao", 3);
    deinterleave.use();
    deinterleave.setInt("gDepth", 0);
    reinterleave.use();
    reinterleave.setInt("tiledAO", 0);
    blurShader.use();
    blurShader.setInt("hbaoInput", 0);
    blurShader.setInt("gPosition", 1);
    debugShader.use();
    debugShader.setInt("hbaoInput", 0);

    hbao.use();
    hbao.setInt("gDepth", 0);
    hbao.setInt("gFaceNormal", 1);
    // Rotate the HBAO directions to break up bands. Generate the pattern
    // once so stationary geometry does not shimmer between frames.
    std::default_random_engine generator;
    std::uniform_real_distribution<float> randomFloats(0.0f, 1.0f);
    for (int i = 0; i < 16; ++i)
        hbao.setFloat("jitter[" + std::to_string(i) + "]", randomFloats(generator));
    hbaoPlus.use();
    hbaoPlus.setInt("tiledDepth", 0);
    hbaoPlus.setInt("gFaceNormal", 1);
    // set initial camera rotation
    camera.rotate(0, -45 * 10);

    auto bindTexture = [](int unit, GLuint texture) {
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(GL_TEXTURE_2D, texture);
    };
    bool framebufferFailed = false;
    // render loop
    // -----------
    while (!glfwWindowShouldClose(window))
    {
        // Set frame time
        float currentFrame = static_cast<float>(glfwGetTime());
        deltaTime = currentFrame - lastFrame;
        lastFrame = currentFrame;
        // Check and call events
        processInput(window);
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
        if (framebufferWidth <= 0 || framebufferHeight <= 0)
        {
            // No rendering, allocations, or aspect-ratio division while minimized.
            glfwWaitEventsTimeout(0.1);
            continue;
        }
        if (framebufferWidth != renderWidth || framebufferHeight != renderHeight)
        {
            if (!gBuffer.initialize(framebufferWidth, framebufferHeight))
            {
                framebufferFailed = true;
                break;
            }
            renderWidth = framebufferWidth;
            renderHeight = framebufferHeight;
        }
        glViewport(0, 0, renderWidth, renderHeight);
        // camera
        // ------
        glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom), float(renderWidth) / renderHeight, 0.1f, 500.0f);
        glm::mat4 view = camera.GetViewMatrix();

        // render
        // ------
        // 1. geometry pass: render scene's depth, positions and normals into gbuffer
        // -----------------------------------------------------------------
        glEnable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, gBuffer.framebuffer);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT);
        geometry.use();
        geometry.setMat4("projection", projection);
        geometry.setMat4("view", view);
        drawScene(geometry);

        // 2. generate the visibility texture (white means fully visible)
        // -------------------------------------------------------------
        glDisable(GL_DEPTH_TEST);
        if (usePlus)
        {
            // Group pixels with the same offset in one tile. Each tile contains
            // every fourth row and column, so the atlas may need padding.
            glViewport(0, 0, gBuffer.atlasWidth, gBuffer.atlasHeight);
            glBindFramebuffer(GL_FRAMEBUFFER, gBuffer.depthFBO);
            deinterleave.use();
            bindTexture(0, gBuffer.depth);
            renderQuad();
        }

        const bool halfSize = !usePlus && halfResolution;
        if (halfSize)
            glViewport(0, 0, (renderWidth + 1) / 2, (renderHeight + 1) / 2);
        GLuint target = halfSize ? gBuffer.halfFBO : gBuffer.aoFBO;
        glBindFramebuffer(GL_FRAMEBUFFER, usePlus ? gBuffer.tiledFBO : target);
        Shader& ao = usePlus ? hbaoPlus : hbao;
        ao.use();
        ao.setMat4("projection", projection);
        ao.setFloat("radius", radius);
        ao.setFloat("bias", glm::radians(bias ? 5.0f : 0.0f));
        ao.setBool("distanceWeight", distanceWeight);
        if (!usePlus)
            ao.setBool("useJitter", jitter);
        bindTexture(0, usePlus ? gBuffer.tiledDepth : gBuffer.depth);
        bindTexture(1, gBuffer.faceNormal);
        renderQuad();

        glViewport(0, 0, renderWidth, renderHeight);
        if (usePlus)
        {
            // Restore neighboring pixels before filtering across tile boundaries.
            glBindFramebuffer(GL_FRAMEBUFFER, gBuffer.aoFBO);
            reinterleave.use();
            bindTexture(0, gBuffer.tiledAO);
            renderQuad();
        }

        // 3. depth-aware blur
        // -------------------
        GLuint rawAO = halfSize ? gBuffer.halfAO : gBuffer.ao;
        if (blur)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, gBuffer.blurFBO);
            blurShader.use();
            bindTexture(0, rawAO);
            bindTexture(1, gBuffer.position);
            renderQuad();
        }
        GLuint aoTexture = blur ? gBuffer.blurredAO : rawAO;

        // 4. Lighting Pass or grayscale AO display. A cycles the same
        // AO / unoccluded / AO-only comparison in every implementation.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (debug || lightingMode == 2)
        {
            // debug mode only shows the HBAO texture
            debugShader.use();
            bindTexture(0, aoTexture);
            renderQuad();
        }
        else
        {
            // Both techniques modulate only the ambient term of the same light.
            lighting.use();
            lighting.setBool("useHBAO", lightingMode == 0);
            // send light relevant uniforms
            lighting.setVec3("light.Position", glm::vec3(view * glm::vec4(2.0f, 4.0f, -2.0f, 1.0f)));
            lighting.setVec3("light.Color", glm::vec3(0.2f, 0.2f, 0.7f));
            // Update attenuation parameters
            // The constant term is 1.0 in the shader, so it is not sent as a uniform.
            lighting.setFloat("light.Linear", 0.09f);
            lighting.setFloat("light.Quadratic", 0.032f);
            bindTexture(0, gBuffer.position);
            bindTexture(1, gBuffer.normal);
            bindTexture(3, aoTexture); // add extra HBAO texture to lighting pass
            renderQuad();
        }
        // glfw: swap buffers and poll IO events (keys pressed/released, mouse moved etc.)
        // -------------------------------------------------------------------------------
        sample_help::render(0, statusLines(window));
        glfwSwapBuffers(window);
        glfwPollEvents();
    }
    // optional: de-allocate all resources once they've outlived their purpose:
    // ------------------------------------------------------------------------
    gBuffer.release();
    sample_help::shutdown();
    // glfw: terminate, clearing all previously allocated GLFW resources.
    // ------------------------------------------------------------------
    glfwTerminate();
    return framebufferFailed ? -1 : 0;
}

void drawScene(Shader shader) {
	glm::mat4 model;
	shader.use();
	// room cube
	glEnable(GL_CULL_FACE);		// draw the inside faces
	glCullFace(GL_FRONT);
	model = glm::mat4(1.0);
	model = glm::translate(model, glm::vec3(0.0, 7.0f, 0.0f));
	model = glm::scale(model, glm::vec3(7.5f, 7.5f, 7.5f));
	shader.setMat4("model", model);
	shader.setBool("invertedNormals", 1);
	// invert normals as we're inside the cube
	renderCube();
	// disable invert normals
	shader.setBool("invertedNormals", 0);

	glDisable(GL_CULL_FACE);
	glCullFace(GL_BACK);
	// nanosuit model on the floor
	model = glm::mat4(1.0);
	model = glm::translate(model, glm::vec3(0.0f, 0.0f, 5.0));
	model = glm::rotate(model, glm::radians(-90.0f), glm::vec3(1.0, 0.0, 0.0));
	model = glm::scale(model, glm::vec3(0.5f));
	shader.setMat4("model", model);
	nanosuit.Draw(shader);
}

// renderCube() renders a 2x2x2 cube in NDC.
// -------------------------------------------------
unsigned int cubeVAO = 0;
unsigned int cubeVBO = 0;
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


// renderQuad() renders a 2x2 XY quad in NDC
// -----------------------------------------
unsigned int quadVAO = 0;
unsigned int quadVBO;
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

// process all input: query GLFW whether relevant keys are pressed/released this frame and react accordingly
// ---------------------------------------------------------------------------------------------------------
void processInput(GLFWwindow *window)
{

	if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
		glfwSetWindowShouldClose(window, true);

    const bool fullscreenDown = glfwGetKey(window, GLFW_KEY_F2) == GLFW_PRESS;
    if (fullscreenDown && !fullscreenKeyPressed)
    {
        if (glfwGetWindowMonitor(window))
            glfwSetWindowMonitor(window, nullptr, windowedX, windowedY, windowedWidth, windowedHeight, GLFW_DONT_CARE);
        else
        {
            GLFWmonitor* monitor = glfwGetPrimaryMonitor();
            const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
            if (mode)
            {
                glfwGetWindowPos(window, &windowedX, &windowedY);
                glfwGetWindowSize(window, &windowedWidth, &windowedHeight);
                glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
            }
            else
                std::cout << "Failed to enter fullscreen: no monitor video mode available" << std::endl;
        }
        firstMouse = true;
    }
    fullscreenKeyPressed = fullscreenDown;

    auto toggle = [window](int key, bool& value) {
        static bool pressed[GLFW_KEY_LAST + 1] = {};
        bool down = glfwGetKey(window, key) == GLFW_PRESS;
        if (down && !pressed[key])
            value = !value;
        pressed[key] = down;
    };
    bool previous = usePlus;
    toggle(GLFW_KEY_I, usePlus);
    if (previous != usePlus)
        glfwSetWindowTitle(window, usePlus ? "HBAO+" : "HBAO");
    if (!usePlus)
    {
        toggle(GLFW_KEY_R, halfResolution);
        toggle(GLFW_KEY_J, jitter);
    }
    toggle(GLFW_KEY_F, bias);
    toggle(GLFW_KEY_W, distanceWeight);
    toggle(GLFW_KEY_B, blur);
    toggle(GLFW_KEY_D, debug);

	if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) {
		a_pressed = true;
	}

	if (glfwGetKey(window, GLFW_KEY_A) == GLFW_RELEASE && a_pressed) {
		lightingMode++;
		lightingMode %= 3;
		a_pressed = false;
	}

    if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS)
        radius = std::max(0.05f, radius - deltaTime * 0.5f);
    else if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS)
        radius = std::min(5.0f, radius + deltaTime * 0.5f);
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

		float xoffset = xpos - lastX;
		float yoffset = lastY - ypos;
		// reversed since y-coordinates range from bottom to top
		lastX = xpos;
		lastY = ypos;

		camera.rotate(xoffset, yoffset);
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

		float xoffset = xpos - lastX;
		float yoffset = lastY - ypos;
		// reversed since y-coordinates range from bottom to top
		lastX = xpos;
		lastY = ypos;

		if (xoffset > 0) {
			camera.translate(LEFT, xoffset*0.05);
		}
		else {
			camera.translate(RIGHT, xoffset*-0.05);
		}

		if (yoffset > 0) {
			camera.translate(DOWN, yoffset*0.05);
		}
		else {
			camera.translate(UP, yoffset*-0.05);
		}
	}

	//Zoom
	if (glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS &&
		glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) {
		if (firstMouse)
		{
			lastX = xpos;
			firstMouse = false;
		}

		float xoffset = xpos - lastX;
		// reversed since y-coordinates range from bottom to top
		lastX = xpos;

		if (xoffset > 0) {
			camera.translate(FORWARD, xoffset*0.05);
		}
		else {
			camera.translate(BACKWARD, xoffset*-0.05);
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
	camera.ProcessMouseScroll(yoffset);
}

// glfw: whenever the window size changed (by OS or user resize) this callback function executes
// ---------------------------------------------------------------------------------------------
void framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
	// make sure the viewport matches the new window dimensions; note that width and
	// height will be significantly larger than specified on retina displays.
	// Render targets and viewport are resized together at the start of the next frame.
	framebufferWidth = width;
	framebufferHeight = height;
}
