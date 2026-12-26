/*
    Reflective shadow maps: light-space depth + position + normal + flux ->
    shadowed direct lighting and a sampled, single-bounce diffuse gather.
    Initialization and numbered render passes stay visible in main().
*/
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "modules/camera.h"
#include "modules/filesystem.h"
#include "modules/help_overlay.h"
#include "modules/sample_input.h"
#include "modules/shader_m.h"
#include "modules/window.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
constexpr float LightExtent = 7.0f;
constexpr float LightNear = 0.1f, LightFar = 30.0f;
constexpr int ShadowSize = 4096;
constexpr int MaxSamples = 128;
const std::array<int, 3> Resolutions = {128, 256, 512};
const std::array<int, 3> SampleCounts = {16, 64, 128};
struct Object { glm::mat4 model; glm::vec3 color; };
Camera camera({-9, 6, 13}, {0, 1, 0}, -56, -18);
GLuint cubeVAO = 0, cubeVBO = 0;
std::vector<Object> objects;
double lastMouseX = 0, lastMouseY = 0;
int dragButton = -1;
int mode = 0, sampleIndex = 1, resolutionIndex = 1, attachment = -1; // -1 shows all four RSM buffers.
bool shadows = true, panels = true, alternateLight = false;
float radius = 0.35f, gain = 1.0f;

void processInput(GLFWwindow *window);
void mouseCallback(GLFWwindow *window, double x, double y);
void scrollCallback(GLFWwindow *, double, double y);
void addBox(glm::vec3 center, glm::vec3 size, glm::vec3 color, float yaw = 0);
void renderScene(const Shader &shader);
void require(bool condition, const char *message);
} // namespace

int main()
{
    GLFWwindow *window = nullptr;
    try
    {
        // Window, shared camera/input, and help modules.
        require(glfwInit() == GLFW_TRUE, "Could not initialize GLFW");
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
        window = glfwCreateWindow(1280, 800, "Reflective Shadow Mapping", nullptr, nullptr);
        require(window != nullptr, "Could not create an OpenGL 3.3 window");
        glfwMakeContextCurrent(window);
        require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0,
                "Could not load OpenGL functions");
        glfwSwapInterval(1);
        glfwSetFramebufferSizeCallback(window, sample_window::framebuffer_size_callback);
        glfwSetCursorPosCallback(window, mouseCallback);
        glfwSetScrollCallback(window, scrollCallback);
        icon(window);
        std::cout << "OpenGL: " << glGetString(GL_VERSION) << " | " << glGetString(GL_RENDERER) << '\n';
        sample_help::initialize(window, {{"Esc", "Exit sample"}, {"F2", "Switch to fullscreen"},
            {"Alt + LMB", "Orbit camera"}, {"Alt + MMB", "Pan camera"},
            {"Alt + RMB", "Dolly camera"}, {"Mouse wheel", "Zoom camera"}, {"R", "Reset camera"},
            {"T", "Combined / direct only / indirect only"}, {"Space", "Toggle direct shadows"},
            {"N", "Gather samples: 16 / 64 / 128"}, {"M", "RSM resolution: 128 / 256 / 512"},
            {"[ / ]", "Decrease / increase gather radius"}, {"- / =", "Decrease / increase indirect gain"},
            {"L", "Change light direction"}, {"F", "Show / hide RSM debug panel"},
            {"V", "RSM overview / depth / position / normal / flux"}});

        Shader rsmShader(FileSystem::getSamplePath("shader/scene.vert").c_str(),
                         FileSystem::getSamplePath("shader/rsm.frag").c_str());
        Shader shadowShader(FileSystem::getSamplePath("shader/scene.vert").c_str(),
                            FileSystem::getSamplePath("shader/depth.frag").c_str());
        Shader sceneShader(FileSystem::getSamplePath("shader/scene.vert").c_str(),
                           FileSystem::getSamplePath("shader/scene.frag").c_str());
        Shader debugShader(FileSystem::getSamplePath("shader/debug.vert").c_str(),
                           FileSystem::getSamplePath("shader/debug.frag").c_str());
        Shader filterShader(FileSystem::getSamplePath("shader/debug.vert").c_str(),
                            FileSystem::getSamplePath("shader/filter.frag").c_str());
        Shader compositeShader(FileSystem::getSamplePath("shader/debug.vert").c_str(),
                               FileSystem::getSamplePath("shader/composite.frag").c_str());
        for (GLuint program : {rsmShader.ID, shadowShader.ID, sceneShader.ID, debugShader.ID, filterShader.ID, compositeShader.ID})
        {
            GLint linked = GL_FALSE;
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            require(linked == GL_TRUE, "Could not link a sample shader");
        }
        for (auto *shader : {&sceneShader, &debugShader})
        {
            shader->use();
            shader->setInt("rsmPosition", 1);
            shader->setInt("rsmNormal", 2);
            shader->setInt("rsmFlux", 3);
        }
        debugShader.use();
        debugShader.setInt("rsmDepth", 0);
        sceneShader.use();
        sceneShader.setInt("shadowDepth", 0);
        filterShader.use();
        filterShader.setInt("indirectLight", 0);
        filterShader.setInt("surfacePosition", 1);
        filterShader.setInt("surfaceNormal", 2);
        compositeShader.use();
        compositeShader.setInt("directLight", 0);
        compositeShader.setInt("indirectLight", 1);
        compositeShader.setInt("surfacePosition", 2);

        // Procedural boxes provide a closed floor, colored walls, and occluders.
        // Exactly the same geometry/materials are used in both rendering passes.
        std::vector<float> vertices;
        const std::array<glm::vec3, 6> normals = {{{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}}};
        const int corners[] = {0, 1, 2, 0, 2, 3};
        for (const auto &n : normals)
        {
            const glm::vec3 u = std::abs(n.y) > 0.5f ? glm::vec3(1,0,0)
                : glm::normalize(glm::cross(glm::vec3(0,1,0), n));
            const glm::vec3 v = glm::cross(n, u);
            const std::array<glm::vec3, 4> face = {{n-u-v, n+u-v, n+u+v, n-u+v}};
            for (int corner : corners)
            {
                const glm::vec3 p = face[corner] * 0.5f;
                vertices.insert(vertices.end(), {p.x, p.y, p.z, n.x, n.y, n.z});
            }
        }
        glGenVertexArrays(1, &cubeVAO);
        glGenBuffers(1, &cubeVBO);
        glBindVertexArray(cubeVAO);
        glBindBuffer(GL_ARRAY_BUFFER, cubeVBO);
        glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STATIC_DRAW);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void *>(3 * sizeof(float)));
        glEnableVertexAttribArray(1);
        addBox({0,-0.15f,0}, {8.4f,0.3f,8.4f}, {0.72f,0.72f,0.72f});
        addBox({0,2,-4.1f}, {8.4f,4,0.2f}, {0.75f,0.08f,0.045f});
        addBox({4.1f,2,0}, {0.2f,4,8.4f}, {0.08f,0.65f,0.12f});
        addBox({-1.6f,1.3f,-0.9f}, {1.8f,2.6f,1.8f}, {0.76f,0.76f,0.73f}, -18);
        addBox({1.6f,0.65f,0.9f}, {1.6f,1.3f,1.6f}, {0.76f,0.76f,0.73f}, 22);
        addBox({-2.7f,0.35f,2.5f}, {1,0.7f,1}, {0.07f,0.22f,0.75f});

        // RSM attachment order: depth, world position, world normal, flux.
        // All are sampled with nearest filtering, and explicitly cleared each pass.
        GLuint rsmFBO = 0, emptyVAO = 0;
        std::array<GLuint, 4> textures{};
        glGenFramebuffers(1, &rsmFBO);
        glGenTextures(static_cast<GLsizei>(textures.size()), textures.data());
        glGenVertexArrays(1, &emptyVAO);
        const GLenum drawBuffers[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2};
        const GLint formats[] = {GL_DEPTH_COMPONENT32F, GL_RGBA32F, GL_RGBA16F, GL_RGBA16F};
        // Direct shadow detail is independent of the lower-resolution RSM lights.
        GLint textureLimit = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &textureLimit);
        const int shadowSize = std::min(ShadowSize, textureLimit);
        GLuint shadowFBO = 0, shadowDepth = 0;
        glGenFramebuffers(1, &shadowFBO);
        glGenTextures(1, &shadowDepth);
        glBindTexture(GL_TEXTURE_2D, shadowDepth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, shadowSize, shadowSize, 0,
                     GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowDepth, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                "Direct shadow framebuffer is incomplete");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        // Camera buffers separate direct/indirect light and surface guides.
        // Two additional textures hold the horizontal and vertical filter results.
        GLuint sceneFBO = 0, sceneDepth = 0;
        std::array<GLuint, 2> filterFBOs{};
        std::array<GLuint, 6> screenTextures{};
        glGenFramebuffers(1, &sceneFBO);
        glGenRenderbuffers(1, &sceneDepth);
        glGenFramebuffers(2, filterFBOs.data());
        glGenTextures(6, screenTextures.data());
        const GLenum sceneBuffers[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3};
        int bufferWidth = 0, bufferHeight = 0;
        const glm::vec3 irradiance(4.0f, 3.8f, 3.5f);
        TextRenderer text;
        const bool textReady = text.Load(FileSystem::getPath("content/fonts/GO-Regular.ttf"), 18);

        int allocatedSize = 0, uploadedSamples = 0;
        const char *modes[] = {"DIRECT + RSM BOUNCE", "DIRECT ONLY", "INDIRECT ONLY"};
        const char *attachments[] = {"Depth", "World position", "World normal", "Reflected flux"};
        double nextTitle = 0;
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        // The composite shader performs the display conversion itself.
        glDisable(GL_FRAMEBUFFER_SRGB);
        std::cout << "Single-bounce diffuse RSM; no secondary visibility. T compares lighting; H shows controls.\n";

        while (!glfwWindowShouldClose(window))
        {
            processInput(window);
            const double now = glfwGetTime();

            int width = 0, height = 0;
            glfwGetFramebufferSize(window, &width, &height);
            if (width <= 0 || height <= 0) { glfwWaitEventsTimeout(0.05); continue; }
            const int size = Resolutions[resolutionIndex], count = SampleCounts[sampleIndex];
            const float projectedTexelArea = 4 * LightExtent * LightExtent / (size * size);
            const int panelWidth = panels ? std::min(width / 3, 340) : 0;
            const int sceneWidth = width - panelWidth;

            // Resize camera and filter buffers with the viewport, including panel toggles.
            if (bufferWidth != sceneWidth || bufferHeight != height)
            {
                for (int i = 0; i < 6; ++i)
                {
                    glBindTexture(GL_TEXTURE_2D, screenTextures[i]);
                    glTexImage2D(GL_TEXTURE_2D, 0, i == 2 ? GL_RGBA32F : GL_RGBA16F,
                                 sceneWidth, height, 0, GL_RGBA, GL_FLOAT, nullptr);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                    glBindFramebuffer(GL_FRAMEBUFFER, i < 4 ? sceneFBO : filterFBOs[i-4]);
                    glFramebufferTexture2D(GL_FRAMEBUFFER, i < 4 ? GL_COLOR_ATTACHMENT0+i : GL_COLOR_ATTACHMENT0,
                                           GL_TEXTURE_2D, screenTextures[i], 0);
                    if (i >= 4)
                        require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                                "Indirect filter framebuffer is incomplete");
                }
                glBindRenderbuffer(GL_RENDERBUFFER, sceneDepth);
                glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, sceneWidth, height);
                glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, sceneDepth);
                glDrawBuffers(4, sceneBuffers);
                require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                        "Camera lighting framebuffer is incomplete");
                bufferWidth = sceneWidth;
                bufferHeight = height;
            }

            // 1. Allocate / resize all RSM attachments together, before rendering.
            // -----------------------------------------------------------------
            if (allocatedSize != size)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, rsmFBO);
                for (int i = 0; i < 4; ++i)
                {
                    glBindTexture(GL_TEXTURE_2D, textures[i]);
                    glTexImage2D(GL_TEXTURE_2D, 0, formats[i], size, size, 0,
                                 i == 0 ? GL_DEPTH_COMPONENT : GL_RGBA, GL_FLOAT, nullptr);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                    glFramebufferTexture2D(GL_FRAMEBUFFER, i == 0 ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0 + i - 1,
                                           GL_TEXTURE_2D, textures[i], 0);
                }
                glDrawBuffers(3, drawBuffers);
                require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                        "Reflective shadow map framebuffer is incomplete");
                allocatedSize = size;
            }

            // 2. Radial importance samples, rotated per camera pixel in the shader.
            // -------------------------------------------------------------------
            if (uploadedSamples != count)
            {
                std::array<float, MaxSamples * 2> samples{};
                for (int i = 0; i < count; ++i)
                {
                    const float r = (i + 0.5f) / count;
                    const float angle = i * 2.39996323f; // Golden angle.
                    samples[2*i] = r * std::cos(angle);
                    samples[2*i+1] = r * std::sin(angle);
                }
                sceneShader.use();
                glUniform2fv(glGetUniformLocation(sceneShader.ID, "diskSamples[0]"), count, samples.data());
                uploadedSamples = count;
            }

            // 3. Render detailed direct-shadow depth, then the smaller RSM records.
            // --------------------------------------------------------------------
            const glm::vec3 lightDirection = glm::normalize(alternateLight ? glm::vec3(0.7f,1,0.65f) : glm::vec3(-1,1.2f,0.3f));
            const glm::vec3 target(0, 1.5f, 0);
            const glm::mat4 lightMatrix = glm::ortho(-LightExtent, LightExtent, -LightExtent, LightExtent, LightNear, LightFar)
                * glm::lookAt(target + lightDirection * 14.0f, target, glm::vec3(0,1,0));
            glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
            glViewport(0, 0, shadowSize, shadowSize);
            glClear(GL_DEPTH_BUFFER_BIT);
            shadowShader.use();
            shadowShader.setMat4("viewProjection", lightMatrix);
            renderScene(shadowShader);
            glBindFramebuffer(GL_FRAMEBUFFER, rsmFBO);
            glViewport(0, 0, size, size);
            const float empty[] = {0, 0, 0, 0}, farDepth = 1;
            for (int i = 0; i < 3; ++i) glClearBufferfv(GL_COLOR, i, empty);
            glClearBufferfv(GL_DEPTH, 0, &farDepth);
            rsmShader.use();
            rsmShader.setMat4("viewProjection", lightMatrix);
            rsmShader.setVec3("lightDirection", lightDirection);
            rsmShader.setVec3("lightIrradiance", irradiance);
            rsmShader.setFloat("projectedTexelArea", projectedTexelArea);
            renderScene(rsmShader); // Include surfaces outside the camera view.

            // 4. Shade the camera view: PCF direct shadows + diffuse RSM gather.
            // ---------------------------------------------------------------
            glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
            glViewport(0, 0, sceneWidth, height);
            for (int i = 0; i < 4; ++i) glClearBufferfv(GL_COLOR, i, empty);
            glClear(GL_DEPTH_BUFFER_BIT);
            for (int i = 0; i < 4; ++i)
            {
                glActiveTexture(GL_TEXTURE0 + i);
                glBindTexture(GL_TEXTURE_2D, i == 0 ? shadowDepth : textures[i]);
            }
            sceneShader.use();
            sceneShader.setMat4("viewProjection", glm::perspective(glm::radians(camera.Zoom),
                static_cast<float>(sceneWidth) / height, 0.1f, 100.0f) * camera.GetViewMatrix());
            sceneShader.setMat4("lightMatrix", lightMatrix);
            sceneShader.setVec3("lightDirection", lightDirection);
            sceneShader.setVec3("lightIrradiance", irradiance);
            sceneShader.setInt("sampleCount", count);
            sceneShader.setInt("mode", mode);
            sceneShader.setBool("shadows", shadows);
            sceneShader.setFloat("radius", radius);
            sceneShader.setFloat("indirectGain", gain);
            sceneShader.setFloat("shadowTexelDepth", (2 * LightExtent / shadowSize) / (LightFar - LightNear));
            renderScene(sceneShader);

            // 5. Filter indirect lighting along matching surfaces, in linear light.
            // -------------------------------------------------------------------
            glDisable(GL_DEPTH_TEST);
            glBindVertexArray(emptyVAO);
            filterShader.use();
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, screenTextures[2]);
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, screenTextures[3]);
            for (int pass = 0; pass < 2; ++pass)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, filterFBOs[pass]);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, screenTextures[pass == 0 ? 1 : 4]);
                glUniform2i(glGetUniformLocation(filterShader.ID, "direction"), pass == 0 ? 1 : 0, pass == 0 ? 0 : 1);
                glDrawArrays(GL_TRIANGLES, 0, 3);
            }

            // 6. Combine sharp direct light with filtered bounce, then display.
            // ---------------------------------------------------------------
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, width, height);
            glClearColor(0.025f, 0.03f, 0.045f, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glViewport(0, 0, sceneWidth, height);
            compositeShader.use();
            compositeShader.setInt("mode", mode);
            compositeShader.setFloat("indirectGain", gain);
            const GLuint compositeTextures[] = {screenTextures[0], screenTextures[5], screenTextures[2]};
            for (int i = 0; i < 3; ++i)
            {
                glActiveTexture(GL_TEXTURE0+i);
                glBindTexture(GL_TEXTURE_2D, compositeTextures[i]);
            }
            glDrawArrays(GL_TRIANGLES, 0, 3);

            // 7. Inspect RSM records alongside the scene, then draw shared help.
            // ---------------------------------------------------------------
            const int columns = attachment < 0 ? 2 : 1;
            const int side = std::max(1, std::min((panelWidth - 12) / columns - 8,
                                                  (height - 90) / columns - 32));
            const int left = sceneWidth + (panelWidth - columns * (side + 8)) / 2 + 4;
            // Use the same top-left coordinates for each preview and its label.
            auto previewOrigin = [&](int i) {
                return glm::ivec2(left + (i % columns) * (side + 8), 104 + (i / columns) * (side + 32));
            };
            if (panels)
            {
                for (int i = 0; i < 4; ++i)
                {
                    glActiveTexture(GL_TEXTURE0 + i);
                    glBindTexture(GL_TEXTURE_2D, textures[i]);
                }
                debugShader.use();
                debugShader.setFloat("projectedTexelArea", projectedTexelArea);
                for (int i = 0; i < columns * columns; ++i)
                {
                    const glm::ivec2 origin = previewOrigin(i);
                    glViewport(origin.x, height - origin.y - side, side, side);
                    debugShader.setInt("attachment", attachment < 0 ? i : attachment);
                    glDrawArrays(GL_TRIANGLES, 0, 3);
                }
            }
            glViewport(0, 0, width, height);
            std::ostringstream activity;
            activity.precision(2);
            activity << std::fixed << modes[mode] << " | shadow " << shadowSize << " | RSM " << size << " | samples " << count
                     << " | radius " << radius << " | gain " << gain << " | shadows " << (shadows ? "on" : "off");
            if (textReady)
            {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                text.setWindowSize(width, height);
                text.RenderBox(0, 0, static_cast<float>(width), 34, {0.025f,0.03f,0.05f,0.9f});
                text.RenderBox(0, height - 62.0f, static_cast<float>(sceneWidth), 62, {0.025f,0.03f,0.05f,0.9f});
                auto label = [&](const std::string &line, float x, float y, float scale = 0.8f) {
                    text.RenderText(line, x, y, scale, {0.92f,0.95f,1});
                };
                label(activity.str(), 12, 12, std::min(0.8f, width / 1400.0f));
                label("T: compare direct / indirect | N: samples | M: resolution | H: controls", 12, height - 48.0f,
                      std::min(0.8f, sceneWidth / 950.0f));
                label("One diffuse bounce; no secondary visibility (light leaks are possible).", 12, height - 24.0f,
                      std::min(0.8f, sceneWidth / 950.0f));
                if (panels)
                {
                    label("Reflective shadow map  [V]", sceneWidth + 12.0f, 48, std::min(0.85f, panelWidth / 340.0f));
                    for (int i = 0; i < columns * columns; ++i)
                    {
                        const glm::vec2 origin = previewOrigin(i);
                        label(attachments[attachment < 0 ? i : attachment], origin.x,
                              origin.y - 22.0f, std::min(0.78f, side / 180.0f));
                    }
                }
                glDisable(GL_BLEND);
            }
            sample_help::render(42);
            glEnable(GL_DEPTH_TEST);
            if (now >= nextTitle)
            {
                glfwSetWindowTitle(window, ("Reflective Shadow Mapping | " + activity.str()).c_str());
                nextTitle = now + 0.25;
            }
            glfwSwapBuffers(window);
        }

        // Release GL resources while the context is still current.
        text.release();
        sample_help::shutdown();
        glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
        glDeleteFramebuffers(1, &rsmFBO);
        glDeleteTextures(1, &shadowDepth);
        glDeleteFramebuffers(1, &shadowFBO);
        glDeleteTextures(6, screenTextures.data());
        glDeleteFramebuffers(1, &sceneFBO);
        glDeleteRenderbuffers(1, &sceneDepth);
        glDeleteFramebuffers(2, filterFBOs.data());
        glDeleteVertexArrays(1, &emptyVAO);
        glDeleteVertexArrays(1, &cubeVAO);
        glDeleteBuffers(1, &cubeVBO);
        for (GLuint program : {rsmShader.ID, shadowShader.ID, sceneShader.ID, debugShader.ID, filterShader.ID, compositeShader.ID}) glDeleteProgram(program);
        glfwDestroyWindow(window);
        glfwTerminate();
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Reflective shadow mapping: " << error.what() << '\n';
        if (window) { sample_help::shutdown(); glfwDestroyWindow(window); }
        glfwTerminate();
        return 1;
    }
}

namespace
{
void processInput(GLFWwindow *window)
{
    sample_input::poll(window);
    if (sample_input::pressed[GLFW_KEY_F2] && !glfwGetWindowMonitor(window))
    {
        GLFWmonitor *monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode *videoMode = monitor ? glfwGetVideoMode(monitor) : nullptr;
        if (videoMode)
            glfwSetWindowMonitor(window, monitor, 0, 0, videoMode->width, videoMode->height, videoMode->refreshRate);
    }
    if (sample_input::pressed[GLFW_KEY_R])
    {
        camera = Camera({-9,6,13}, {0,1,0}, -56,-18);
        dragButton = -1;
    }
    if (sample_input::pressed[GLFW_KEY_T]) mode = (mode + 1) % 3;
    if (sample_input::pressed[GLFW_KEY_SPACE]) shadows = !shadows;
    if (sample_input::pressed[GLFW_KEY_N]) sampleIndex = (sampleIndex + 1) % 3;
    if (sample_input::pressed[GLFW_KEY_M]) resolutionIndex = (resolutionIndex + 1) % 3;
    if (sample_input::pressed[GLFW_KEY_L]) alternateLight = !alternateLight;
    if (sample_input::pressed[GLFW_KEY_F]) panels = !panels;
    if (sample_input::pressed[GLFW_KEY_V]) attachment = attachment == 3 ? -1 : attachment + 1;
    if (sample_input::pressed[GLFW_KEY_LEFT_BRACKET]) radius = std::max(0.05f, radius - 0.05f);
    if (sample_input::pressed[GLFW_KEY_RIGHT_BRACKET]) radius = std::min(0.65f, radius + 0.05f);
    if (sample_input::pressed[GLFW_KEY_MINUS]) gain = std::max(0.0f, gain - 0.25f);
    if (sample_input::pressed[GLFW_KEY_EQUAL]) gain = std::min(6.0f, gain + 0.25f);
}

void mouseCallback(GLFWwindow *window, double x, double y)
{
    const bool alt = glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS
                  || glfwGetKey(window, GLFW_KEY_RIGHT_ALT) == GLFW_PRESS;
    int button = -1;
    if (alt)
        for (int candidate : {GLFW_MOUSE_BUTTON_LEFT, GLFW_MOUSE_BUTTON_MIDDLE, GLFW_MOUSE_BUTTON_RIGHT})
            if (glfwGetMouseButton(window, candidate) == GLFW_PRESS) { button = candidate; break; }

    // Start each gesture at the current cursor position, including button changes.
    if (button != -1 && button == dragButton)
    {
        const float dx = static_cast<float>(x - lastMouseX);
        const float dy = static_cast<float>(lastMouseY - y);
        if (button == GLFW_MOUSE_BUTTON_LEFT) camera.rotate(dx, dy);
        else if (button == GLFW_MOUSE_BUTTON_MIDDLE)
        {
            camera.translate(LEFT, dx * 0.05f);
            camera.translate(DOWN, dy * 0.05f);
        }
        else camera.translate(FORWARD, dx * 0.05f);
    }
    dragButton = button;
    lastMouseX = x;
    lastMouseY = y;
}
void scrollCallback(GLFWwindow *, double, double y) { camera.ProcessMouseScroll(static_cast<float>(y)); }

void addBox(glm::vec3 center, glm::vec3 size, glm::vec3 color, float yaw)
{
    objects.push_back({glm::scale(glm::rotate(glm::translate(glm::mat4(1), center),
        glm::radians(yaw), glm::vec3(0,1,0)), size), color});
}
void renderScene(const Shader &shader)
{
    glBindVertexArray(cubeVAO);
    for (const auto &object : objects)
    {
        shader.setMat4("model", object.model);
        shader.setVec3("baseColor", object.color);
        glDrawArrays(GL_TRIANGLES, 0, 36);
    }
}
void require(bool condition, const char *message)
{
    if (!condition) throw std::runtime_error(message);
}
} // namespace
