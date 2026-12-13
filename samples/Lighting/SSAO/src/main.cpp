/* 
 *	Screen Space Ambient Occlusion (SSAO)
 *		Occlusion approximation
 */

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

const static unsigned int KERNEL_SIZE = 64;

// callbacks
void framebuffer_size_callback(GLFWwindow* window, int width, int height);
void mouse_callback(GLFWwindow* window, double xpos, double ypos);
// current Mouse position 
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset);
void processInput(GLFWwindow *window);
/* load texture */
unsigned int loadTexture(const char *path, bool gammaCorrection);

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

bool i_pressed = false;
bool l_pressed = false;
bool a_pressed = false;
bool d_pressed = false;
bool b_pressed = false;
bool n_pressed = false;
bool f_pressed = false;

bool debug = false;
bool blur = true;
bool hammersley = false;
bool sharedLighting = false;
bool oglSelfOcclusionFix = true;

float radius = 0.5f;
// OGLDev uses a fixed spatial kernel and a separate depth-range rejection threshold.
float oglDepthRange = 1.5f;
/* Use I to switch between LearnOpenGL and OGLDev implementations at runtime. */
SSAOImplementation implementation = SSAOImplementation::LearnOpenGL;
const char* implementationNames[] = {
    "LearnOpenGL hemisphere", "OGLDev stored position", "OGLDev depth reconstruction"
};

// camera
Camera camera(glm::vec3(0.0f, 8.0f, 8.0f));


float lastX = SCR_WIDTH / 2.0;
float lastY = SCR_HEIGHT / 2.0;
bool firstMouse = true;

// model
Model nanosuit;
unsigned int woodTexture;

// timing 
float deltaTime = 0.0f; // time between current frame and last frame
float lastFrame = 0.0f; // time of last frame

/* accelerating interpolation function */
float lerp(float a, float b, float f)
{
	// places more samples closer to its origin
	return a + f * (b - a);
}

std::vector<std::string> statusLines(GLFWwindow* window)
{
    const bool learn = implementation == SSAOImplementation::LearnOpenGL;
    auto number = [](float value, int precision = 3) {
        std::ostringstream text;
        text << std::fixed << std::setprecision(precision) << value;
        return text.str();
    };
    const char* lightingModes[] = {"Lit + AO", "Lit without AO", "AO only"};
    return {
        std::string("I: ") + implementationNames[static_cast<int>(implementation)],
        std::string("F2: ") + (glfwGetWindowMonitor(window) ? "Fullscreen" : "Windowed")
            + " | framebuffer: " + std::to_string(framebufferWidth) + " x " + std::to_string(framebufferHeight),
        std::string("Q/E: ") + (learn ? "radius " : "depth range ") + number(learn ? radius : oglDepthRange)
            + (learn ? " | saved OGLDev depth range: " : " | saved LearnOpenGL radius: ") + number(learn ? oglDepthRange : radius),
        std::string("B: blur ") + (blur ? "ON" : "OFF") + " | D: AO view " + (debug ? "ON" : "OFF")
            + " | A: " + lightingModes[lightingMode],
        std::string("N: Hammersley ") + (hammersley ? "ON" : "OFF") + (learn ? "" : " (LearnOpenGL only)")
            + " | FOV: " + number(camera.Zoom, 1) + " deg | samples: " + std::to_string(KERNEL_SIZE),
        std::string("F: OGLDev flat-surface fix ") + (oglSelfOcclusionFix ? "ON" : "OFF")
            + (learn ? " (OGLDev only)" : ""),
        learn ? "Kernel: normal-oriented hemisphere | bias: 0.025 | visibility power: 1"
              : (oglSelfOcclusionFix ? "Kernel: reconstructed-normal hemisphere | bias: 0.025 + pixel tolerance | power: 1"
                                     : "Kernel: reference 3D (flat-wall self-occlusion) | bias: 0.000 | power: 2"),
        std::string("L: ") + (sharedLighting ? "Shared: albedo 0.95 | ambient 0.30 | diffuse 0.50 | specular 0.10"
            : (learn ? "Tutorial lighting: blue point light, albedo 0.95"
                     : "Tutorial lighting: directional light, textured materials"))
    };
}

void toggleFullscreen(GLFWwindow* window)
{
    if (glfwGetWindowMonitor(window))
        glfwSetWindowMonitor(window, nullptr, windowedX, windowedY, windowedWidth, windowedHeight, GLFW_DONT_CARE);
    else
    {
        glfwGetWindowPos(window, &windowedX, &windowedY);
        glfwGetWindowSize(window, &windowedWidth, &windowedHeight);
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        int monitorCount = 0, bestOverlap = 0;
        GLFWmonitor** monitors = glfwGetMonitors(&monitorCount);
        // Prefer the monitor containing most of the window, including on multi-monitor desktops.
        for (int i = 0; i < monitorCount; ++i)
        {
            int x, y, width, height;
            glfwGetMonitorWorkarea(monitors[i], &x, &y, &width, &height);
            const int overlapWidth = std::max(0, std::min(windowedX + windowedWidth, x + width) - std::max(windowedX, x));
            const int overlapHeight = std::max(0, std::min(windowedY + windowedHeight, y + height) - std::max(windowedY, y));
            const int overlap = overlapWidth * overlapHeight;
            if (overlap > bestOverlap)
            {
                monitor = monitors[i];
                bestOverlap = overlap;
            }
        }
        const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
        if (mode)
            glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
        else
            std::cout << "Failed to enter fullscreen: no monitor video mode available" << std::endl;
    }
    firstMouse = true;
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
    GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "SSAO", nullptr, nullptr);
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
        {"I", "Cycle SSAO implementation"},
        {"L", "Toggle shared / tutorial lighting"},
        {"A", "Cycle lighting: AO / no AO / AO only"},
        {"B", "Toggle blur"},
        {"D", "Toggle grayscale AO view"},
        {"N", "Toggle Hammersley (LearnOpenGL)"},
        {"F", "Toggle OGLDev flat-surface fix"},
        {"Q / E", "Adjust radius / OGLDev depth range"}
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
    Shader geometryLearn = shader("shader/gBufferShader.vert", "shader/gBufferShader.frag");
    Shader geometryPosition = shader("shader/oglGPass.vert", "shader/oglGPass.frag");
    Shader geometryDepth = shader("shader/oglGPass.vert", "shader/oglDepth.frag");
    Shader lightingLearn = shader("shader/ssao.vert", "shader/ssao_lighting.frag");
    Shader lightingOGLDev = shader("shader/oglLighting.vert", "shader/oglLighting.frag");
    Shader ssaoLearn = shader("shader/ssao.vert", "shader/ssao.frag");
    // Both OGLDev modes use the same kernel and depth test for direct comparison.
    Shader ssaoOGLDev = shader("shader/oglssao.vert", "shader/oglssao.frag");
    Shader blurLearn = shader("shader/ssao.vert", "shader/ssao_blur.frag");
    Shader blurOGLDev = shader("shader/oglBlur.vert", "shader/oglBlur.frag");
    Shader debugShader = shader("shader/ssao.vert", "shader/ssao_debug.frag");

    // load models
    // -----------
    nanosuit = Model(FileSystem::getPath("content/models/nanosuit/nanosuit.obj").c_str());

    // textures
    // --------
    woodTexture = loadTexture(FileSystem::getPath("content/images/wood.png").c_str(), false);

    // configure g-buffer framebuffer
    // ------------------------------
    // Attachment setup and completeness checks are in SSAOGBuffer::initialize.
    int renderWidth = std::max(framebufferWidth, 1);
    int renderHeight = std::max(framebufferHeight, 1);
    SSAOGBuffer gBuffer;
    if (!gBuffer.initialize(renderWidth, renderHeight, implementation))
    {
        gBuffer.release();
        sample_help::shutdown();
        glfwTerminate();
        return -1;
    }
    SSAOImplementation bufferImplementation = implementation;

    // create framebuffer to hold SSAO processing stage
    // -----------------------------------------------
    // The first framebuffer stores AO; the second holds the optional blur stage.
    GLuint aoFramebuffers[2], aoTextures[2];
    glGenFramebuffers(2, aoFramebuffers);
    glGenTextures(2, aoTextures);
    auto resizeAOBuffers = [&](int width, int height) {
        for (int i = 0; i < 2; ++i)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, aoFramebuffers[i]);
            glBindTexture(GL_TEXTURE_2D, aoTextures[i]);
            // SSAO color buffer
            // Ambient occlusion result --> single grayscale value
            // we only need a single GL_RED component
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, width, height, 0, GL_RED, GL_FLOAT, nullptr);
            // OGLDev's blur uses half-texel offsets, which require linear filtering.
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, aoTextures[i], 0);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                std::cout << (i == 0 ? "SSAO Framebuffer not complete!" : "SSAO Blur Framebuffer not complete!") << std::endl;
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                return false;
            }
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return true;
    };
    if (!resizeAOBuffers(renderWidth, renderHeight))
    {
        gBuffer.release();
        glDeleteFramebuffers(2, aoFramebuffers);
        glDeleteTextures(2, aoTextures);
        sample_help::shutdown();
        glfwTerminate();
        return -1;
    }

    // generate sample kernel
    // ----------------------
    std::uniform_real_distribution<float> randomFloats(0.0f, 1.0f);
    // random floats between 0.0 - 1.0
    std::default_random_engine generator;
    std::vector<glm::vec3> ssaoKernel, oglKernel, ssaoNoise;
    for (unsigned int i = 0; i < KERNEL_SIZE; ++i) // 64 sample values
    {
        // varying the x and y direction in tangent space between -1.0 and 1.0
        glm::vec3 sample(randomFloats(generator) * 2.0f - 1.0f,
                         randomFloats(generator) * 2.0f - 1.0f,
                         randomFloats(generator)); // varying z direction between 0.0 and 1.0
        // if we'd vary the z direction between -1.0 and 1.0 as well, we'd
        // have a sphere sample kernel
        sample = glm::normalize(sample) * randomFloats(generator);
        float scale = float(i) / float(KERNEL_SIZE);
        // scale samples s.t. they're more aligned to center of kernel / close to the origin
        // Use an acceleration function so more points are
        // located closer to the origin
        scale = lerp(0.1f, 1.0f, scale * scale);
        ssaoKernel.push_back(sample * scale);

        // ogldev: the unnormalized 3D kernel uses both positive and negative z directions.
        glm::vec3 sphereSample(randomFloats(generator) * 2.0f - 1.0f,
                               randomFloats(generator) * 2.0f - 1.0f,
                               randomFloats(generator) * 2.0f - 1.0f);
        oglKernel.push_back(sphereSample * scale);
    }

    // generate noise texture
    // to reduce number of samples required
    // ----------------------------
    // Introducing some randomness onto the LearnOpenGL sample kernels:
    // 4x4 array of random rotation vectors oriented around the
    // tangent-space surface normal.
    for (int i = 0; i < 16; ++i)
        ssaoNoise.emplace_back(randomFloats(generator) * 2.0f - 1.0f,
                               randomFloats(generator) * 2.0f - 1.0f,
                               0.0f); // leave z at 0.0 so we rotate around the z axis (in tangent space)

    // reduce number of samples necessary to get good results
    // create small texture of random rotation vectors that we tile over the screen
    // create 4x4 texture that holds the random rotation vectors
    GLuint noiseTexture;
    glGenTextures(1, &noiseTexture);
    glBindTexture(GL_TEXTURE_2D, noiseTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB32F, 4, 4, 0, GL_RGB, GL_FLOAT, ssaoNoise.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    // set wrapping method to GL_REPEAT (properly tiles over the screen)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT); // repeat texNoise all over the screen

    // Shader configuration
    // --------------------
    lightingLearn.use();
    lightingLearn.setInt("gPosition", 0);
    lightingLearn.setInt("gNormal", 1);
    lightingLearn.setInt("gAlbedo", 2);
    lightingLearn.setInt("ssao", 3);
    ssaoLearn.use();
    ssaoLearn.setInt("gPosition", 0);
    ssaoLearn.setInt("gNormal", 1);
    ssaoLearn.setInt("texNoise", 2);
    ssaoOGLDev.use();
    ssaoOGLDev.setInt("gPositionMap", 0);
    ssaoOGLDev.setInt("gDepthMap", 1);
    // Send kernel samples once; projection and rotation settings update each frame.
    for (unsigned int i = 0; i < KERNEL_SIZE; ++i)
    {
        ssaoLearn.use();
        ssaoLearn.setVec3("samples[" + std::to_string(i) + "]", ssaoKernel[i]);
        ssaoOGLDev.use();
        ssaoOGLDev.setVec3("gKernel[" + std::to_string(i) + "]", oglKernel[i]);
    }
    blurLearn.use();
    blurLearn.setInt("ssaoInput", 0);
    blurOGLDev.use();
    blurOGLDev.setInt("gColorMap", 0);
    debugShader.use();
    debugShader.setInt("ssaoInput", 0);
    lightingOGLDev.use();
    // Model::Draw binds material textures starting at unit zero. Reserve a unit
    // above those material slots so the AO map survives mesh rendering.
    lightingOGLDev.setInt("gAOMap", 15);
    lightingOGLDev.setVec3("gConstantAlbedo", glm::vec3(0.95f));
    lightingOGLDev.setVec2("gScreenSize", glm::vec2(renderWidth, renderHeight));
    // lighting info
    // -------------
    /* LIGHTING */
    lightingOGLDev.setVec3("gDirectionalLight.Base.Color", glm::vec3(1.0f));
    lightingOGLDev.setVec3("gDirectionalLight.Direction", glm::vec3(0.0f, -1.0f, 0.0f));
    lightingOGLDev.setFloat("gDirectionalLight.Base.AmbientIntensity", 0.5f);
    lightingOGLDev.setFloat("gDirectionalLight.Base.DiffuseIntensity", 0.6f);
    lightingOGLDev.setFloat("gMatSpecularIntensity", 0.2f);
    lightingOGLDev.setFloat("gSpecularPower", 32.0f);
    // set initial camera rotation
    camera.rotate(0, -45 * 10);

    auto updateTitle = [&]() {
        std::string title = std::string("SSAO - ") + implementationNames[static_cast<int>(implementation)];
        if (implementation != SSAOImplementation::LearnOpenGL)
            title += oglSelfOcclusionFix ? " - hemisphere fix" : " - reference";
        title += " (I: implementation, H: help)";
        glfwSetWindowTitle(window, title.c_str());
        std::cout << title << std::endl;
    };
    updateTitle();
    bool titleFix = oglSelfOcclusionFix;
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
        const bool resized = framebufferWidth != renderWidth || framebufferHeight != renderHeight;
        const bool implementationChanged = bufferImplementation != implementation;
        if (resized || implementationChanged)
        {
            if (!gBuffer.initialize(framebufferWidth, framebufferHeight, implementation)
                || (resized && !resizeAOBuffers(framebufferWidth, framebufferHeight)))
            {
                framebufferFailed = true;
                break;
            }
            renderWidth = framebufferWidth;
            renderHeight = framebufferHeight;
            bufferImplementation = implementation;
        }
        if (implementationChanged || titleFix != oglSelfOcclusionFix)
        {
            updateTitle();
            titleFix = oglSelfOcclusionFix;
        }
        glViewport(0, 0, renderWidth, renderHeight);
        const bool learn = implementation == SSAOImplementation::LearnOpenGL;
        const bool depthOnly = implementation == SSAOImplementation::OGLDevDepth;
        // camera
        // ------
        glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom), float(renderWidth) / renderHeight, 0.1f, 500.0f);
        glm::mat4 view = camera.GetViewMatrix();

        // render
        // ------
        // 1. geometry pass: render scene's geometry/color data into gbuffer
        // -----------------------------------------------------------------
        // LearnOpenGL stores a full G-buffer, OGLDev stores view-space position
        // or depth only, according to the active implementation.
        glEnable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, gBuffer.framebuffer);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_DEPTH_BUFFER_BIT | (depthOnly ? 0 : GL_COLOR_BUFFER_BIT));
        Shader& geometry = learn ? geometryLearn : (depthOnly ? geometryDepth : geometryPosition);
        geometry.use();
        geometry.setMat4("projection", projection);
        geometry.setMat4("view", view);
        drawScene(geometry);

        // 2. generate SSAO texture
        // ------------------------
        // Fullscreen passes must not depend on the scene depth state.
        glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, aoFramebuffers[0]);
        Shader& ssao = learn ? ssaoLearn : ssaoOGLDev;
        ssao.use();
        ssao.setMat4("projection", projection);
        if (learn)
        {
            ssao.setBool("use_hammersley", hammersley);
            ssao.setFloat("radius", radius);
            bindTexture(0, gBuffer.position);
            bindTexture(1, gBuffer.normal);
            bindTexture(2, noiseTexture);
        }
        else
        {
            ssao.setBool("gReconstructPosition", depthOnly);
            ssao.setBool("gFixSelfOcclusion", oglSelfOcclusionFix);
            ssao.setFloat("gSampleRad", oglDepthRange);
            ssao.setFloat("gAspectRatio", float(renderWidth) / renderHeight);
            ssao.setFloat("gTanHalfFOV", std::tan(glm::radians(camera.Zoom) * 0.5f));
            bindTexture(0, gBuffer.position);
            bindTexture(1, gBuffer.depth);
        }
        renderQuad(); // Render to a Full Screen Quad

        // 3. blur SSAO texture to remove noise
        // ------------------------------------
        // Both AO textures clamp at the screen edges.
        if (blur)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, aoFramebuffers[1]);
            Shader& blurShader = learn ? blurLearn : blurOGLDev;
            blurShader.use();
            bindTexture(0, aoTextures[0]);
            renderQuad(); // Render to a Full Screen Quad
        }
        GLuint aoTexture = aoTextures[blur ? 1 : 0];

        // 4. Lighting Pass or grayscale AO display. A cycles the same
        // AO / unoccluded / AO-only comparison in every implementation.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (debug || lightingMode == 2)
        {
            // debug mode only shows the SSAO texture
            debugShader.use();
            bindTexture(0, aoTexture);
            renderQuad();
        }
        else if (learn && !sharedLighting)
        {
            // lighting pass: traditional deferred Blinn-Phong lighting with added screen-space ambient occlusion
            // -----------------------------------------------------------------------------------------------------
            lightingLearn.use();
            lightingLearn.setBool("useSSAO", lightingMode == 0);
            // send light relevant uniforms
            lightingLearn.setVec3("light.Position", glm::vec3(view * glm::vec4(2.0f, 4.0f, -2.0f, 1.0f)));
            lightingLearn.setVec3("light.Color", glm::vec3(0.2f, 0.2f, 0.7f));
            // Update attenuation parameters
            // The constant term is 1.0 in the shader, so it is not sent as a uniform.
            lightingLearn.setFloat("light.Linear", 0.09f);
            lightingLearn.setFloat("light.Quadratic", 0.032f);
            bindTexture(0, gBuffer.position);
            bindTexture(1, gBuffer.normal);
            bindTexture(2, gBuffer.albedo);
            bindTexture(3, aoTexture); // add extra SSAO texture to lighting pass
            renderQuad();
        }
        else
        {
            // Lighting Pass: render scene geometry with directional lighting and AO.
            // Shared lighting uses the same material and light for every AO mode.
            glEnable(GL_DEPTH_TEST);
            lightingOGLDev.use();
            lightingOGLDev.setMat4("projection", projection);
            lightingOGLDev.setMat4("view", view);
            lightingOGLDev.setInt("gShaderType", lightingMode);
            lightingOGLDev.setVec2("gScreenSize", glm::vec2(renderWidth, renderHeight));
            lightingOGLDev.setBool("gUseConstantAlbedo", sharedLighting);
            // Keep the shared white material below clipping while preserving
            // the tutorial's original light intensities in reference mode.
            lightingOGLDev.setFloat("gDirectionalLight.Base.AmbientIntensity", sharedLighting ? 0.3f : 0.5f);
            lightingOGLDev.setFloat("gDirectionalLight.Base.DiffuseIntensity", sharedLighting ? 0.5f : 0.6f);
            lightingOGLDev.setFloat("gMatSpecularIntensity", sharedLighting ? 0.1f : 0.2f);
            lightingOGLDev.setVec3("gEyeWorldPos", camera.Position);
            bindTexture(15, aoTexture); // add extra SSAO texture to lighting pass
            drawScene(lightingOGLDev);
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
    glDeleteFramebuffers(2, aoFramebuffers);
    glDeleteTextures(2, aoTextures);
    glDeleteTextures(1, &noiseTexture);
    sample_help::shutdown();
    // glfw: terminate, clearing all previously allocated GLFW resources.
    // ------------------------------------------------------------------
    glfwTerminate();
    return framebufferFailed ? -1 : 0;
}

void drawScene(Shader shader) {
	glm::mat4 model;
	shader.use();
	shader.setInt("material.texture_diffuse1", 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, woodTexture);

	// room cube
	glEnable(GL_CULL_FACE);		// change cull methode 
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

// renderCube() renders a 1x1 3D cube in NDC.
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


// renderQuad() renders a 1x1 XY quad in NDC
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
        toggleFullscreen(window);
    fullscreenKeyPressed = fullscreenDown;

    if (glfwGetKey(window, GLFW_KEY_I) == GLFW_PRESS)
        i_pressed = true;
    if (glfwGetKey(window, GLFW_KEY_I) == GLFW_RELEASE && i_pressed)
    {
        implementation = static_cast<SSAOImplementation>(
            (static_cast<int>(implementation) + 1) % static_cast<int>(SSAOImplementation::Count));
        i_pressed = false;
    }

    if (glfwGetKey(window, GLFW_KEY_L) == GLFW_PRESS)
        l_pressed = true;
    if (glfwGetKey(window, GLFW_KEY_L) == GLFW_RELEASE && l_pressed)
    {
        sharedLighting = !sharedLighting;
        l_pressed = false;
    }

    if (glfwGetKey(window, GLFW_KEY_F) == GLFW_PRESS)
        f_pressed = true;
    if (glfwGetKey(window, GLFW_KEY_F) == GLFW_RELEASE && f_pressed)
    {
        oglSelfOcclusionFix = !oglSelfOcclusionFix;
        f_pressed = false;
    }

	if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) {
		a_pressed = true;
	}

	if (glfwGetKey(window, GLFW_KEY_A) == GLFW_RELEASE && a_pressed) {
		lightingMode++;
		lightingMode %= 3;
		a_pressed = false;
	}

	if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) {
		d_pressed = true;
	}

	if (glfwGetKey(window, GLFW_KEY_D) == GLFW_RELEASE && d_pressed) {
		debug = !debug;
		d_pressed = false;
	}

	if (glfwGetKey(window, GLFW_KEY_B) == GLFW_PRESS) {
		b_pressed = true;
	}

	if (glfwGetKey(window, GLFW_KEY_B) == GLFW_RELEASE && b_pressed) {
		blur = !blur;
		b_pressed = false;
		if (blur) {
			std::cout << "Blur Enabled" << std::endl;
		}
	}

	if (glfwGetKey(window, GLFW_KEY_N) == GLFW_PRESS) {
		n_pressed = true;
	}

	if (glfwGetKey(window, GLFW_KEY_N) == GLFW_RELEASE && n_pressed) {
		hammersley = !hammersley;
		n_pressed = false;
	}

    float& sampleRange = implementation == SSAOImplementation::LearnOpenGL ? radius : oglDepthRange;
    if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS)
        sampleRange = std::max(0.0f, sampleRange - deltaTime * 0.5f);
    else if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS)
        sampleRange += deltaTime * 0.5f;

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

		//camera.ProcessMouseMovement(xoffset, yoffset);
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
			//lastY = ypos;
			firstMouse = false;
		}

		float xoffset = xpos - lastX;
		//float yoffset = lastY - ypos;
		// reversed since y-coordinates range from bottom to top
		lastX = xpos;
		//lastY = ypos;

		//camera.ProcessMouseMovement(xoffset, yoffset);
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

// utility function for loading a 2D texture from file
// ---------------------------------------------------
unsigned int loadTexture(char const *path, bool gammaCorrection)
{
	/*
	 * Specular and normal maps usually contain linear data. Loading them as sRGB corrupts the lighting calculations.
	 */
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
		else if (nrComponents == 3) {
			internalFormat = (gammaCorrection) ? GL_SRGB : GL_RGB;	// GL_SRGB => OpenGL will correct image to linear color space
			dataFormat = GL_RGB;
		}
		else if (nrComponents == 4) {
			internalFormat = (gammaCorrection) ? GL_SRGB_ALPHA : GL_RGBA; // GL_SRGB_ALPHA => OpenGL will correct image to linear color space
			dataFormat = GL_RGBA;
		}

		glBindTexture(GL_TEXTURE_2D, textureID);
		glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, dataFormat, GL_UNSIGNED_BYTE, data);
		glGenerateMipmap(GL_TEXTURE_2D);

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (internalFormat == GL_RGBA || internalFormat == GL_SRGB_ALPHA) ? GL_CLAMP_TO_EDGE : GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (internalFormat == GL_RGBA || internalFormat == GL_SRGB_ALPHA) ? GL_CLAMP_TO_EDGE : GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

		stbi_image_free(data);
	}
	else
	{
		std::cout << "Texture failed to load at path: " << path << std::endl;
		stbi_image_free(data);
	}

	return textureID;
}
