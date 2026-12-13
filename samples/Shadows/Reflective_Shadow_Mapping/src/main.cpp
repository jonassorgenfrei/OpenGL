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
#include <fstream>
#include <iostream>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
constexpr float LightExtent = 7.0f;
constexpr float LightNear = 0.1f, LightFar = 30.0f;
constexpr int MaxSamples = 128;
const std::array<int, 3> Resolutions = {128, 256, 512};
const std::array<int, 3> SampleCounts = {16, 64, 128};
struct Object { glm::mat4 model; glm::vec3 color; };
Camera camera({-9, 6, 13}, {0, 1, 0}, -56, -18);
GLuint cubeVAO = 0, cubeVBO = 0;
std::vector<Object> objects;
double lastMouseX = 0, lastMouseY = 0;
bool dragging = false;

void mouseCallback(GLFWwindow *window, double x, double y);
void scrollCallback(GLFWwindow *, double, double y);
void addBox(glm::vec3 center, glm::vec3 size, glm::vec3 color, float yaw = 0);
void renderScene(const Shader &shader);
void require(bool condition, const char *message);
double validateRsm(const std::array<GLuint, 4> &textures, int size);
std::vector<unsigned char> readFrame(int width, int height);
double imageEnergy(const std::vector<unsigned char> &pixels);
void capture(const std::string &path, int width, int height);
} // namespace

int main(int argc, char **argv)
{
    bool smoke = false;
    std::string capturePath;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--smoke-test") smoke = true;
        else if (arg == "--capture" && i + 1 < argc) capturePath = argv[++i];
        else { std::cerr << "Usage: Reflective_Shadow_Mapping [--smoke-test] [--capture image.ppm]\n"; return 1; }
    }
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
        if (smoke) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        window = glfwCreateWindow(1280, 800, "Reflective Shadow Mapping", nullptr, nullptr);
        require(window != nullptr, "Could not create an OpenGL 3.3 window");
        glfwMakeContextCurrent(window);
        require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0,
                "Could not load OpenGL functions");
        glfwSwapInterval(smoke ? 0 : 1);
        glfwSetFramebufferSizeCallback(window, sample_window::framebuffer_size_callback);
        glfwSetCursorPosCallback(window, mouseCallback);
        glfwSetScrollCallback(window, scrollCallback);
        icon(window);
        std::cout << "OpenGL: " << glGetString(GL_VERSION) << " | " << glGetString(GL_RENDERER) << '\n';
        sample_help::initialize(window, {{"Esc", "Exit sample"}, {"WASD / Q E", "Move / down and up"},
            {"Hold RMB / wheel", "Look around / zoom"}, {"R", "Reset camera"},
            {"T", "Combined / direct only / indirect only"}, {"Space", "Toggle direct shadows"},
            {"N", "Gather samples: 16 / 64 / 128"}, {"M", "RSM resolution: 128 / 256 / 512"},
            {"[ / ]", "Decrease / increase gather radius"}, {"- / =", "Decrease / increase indirect gain"},
            {"L", "Change light direction"}, {"F", "Show / hide RSM debug panel"},
            {"V", "Debug: depth / position / normal / flux"}});

        Shader rsmShader(FileSystem::getSamplePath("shader/scene.vert").c_str(),
                         FileSystem::getSamplePath("shader/rsm.frag").c_str());
        Shader sceneShader(FileSystem::getSamplePath("shader/scene.vert").c_str(),
                           FileSystem::getSamplePath("shader/scene.frag").c_str());
        Shader debugShader(FileSystem::getSamplePath("shader/debug.vert").c_str(),
                           FileSystem::getSamplePath("shader/debug.frag").c_str());
        for (GLuint program : {rsmShader.ID, sceneShader.ID, debugShader.ID})
        {
            GLint linked = GL_FALSE;
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            require(linked == GL_TRUE, "Could not link a sample shader");
        }
        for (auto *shader : {&sceneShader, &debugShader})
        {
            shader->use();
            shader->setInt("rsmDepth", 0);
            shader->setInt("rsmPosition", 1);
            shader->setInt("rsmNormal", 2);
            shader->setInt("rsmFlux", 3);
        }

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
        const glm::vec3 irradiance(4.0f, 3.8f, 3.5f);
        TextRenderer text;
        const bool textReady = text.Load(FileSystem::getPath("content/fonts/GO-Regular.ttf"), 18);

        int mode = 0, sampleIndex = 1, resolutionIndex = 1, attachment = 3;
        int allocatedSize = 0, uploadedSamples = 0;
        bool shadows = true, panels = true, alternateLight = false;
        float radius = 0.35f, gain = 1.0f;
        const char *modes[] = {"DIRECT + RSM BOUNCE", "DIRECT ONLY", "INDIRECT ONLY"};
        const char *attachments[] = {"Depth (near = white)", "World position (remapped)", "World normal (remapped)", "Reflected flux / texel area"};
        double previous = glfwGetTime(), nextTitle = 0;
        double referenceFlux = 0, directEnergy = 0, indirectEnergy = 0, unshadowedEnergy = 0;
        int frame = 0;
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        // The scene shader performs the display conversion itself.
        glDisable(GL_FRAMEBUFFER_SRGB);
        std::cout << "Single-bounce diffuse RSM; no secondary visibility. T compares lighting; H shows controls.\n";

        while (!glfwWindowShouldClose(window))
        {
            sample_input::poll(window);
            const double now = glfwGetTime();
            const float dt = static_cast<float>(std::min(0.1, now - previous));
            previous = now;
            if (sample_input::down[GLFW_KEY_W]) camera.translate(FORWARD, dt * 5);
            if (sample_input::down[GLFW_KEY_S]) camera.translate(BACKWARD, dt * 5);
            if (sample_input::down[GLFW_KEY_A]) camera.translate(LEFT, dt * 5);
            if (sample_input::down[GLFW_KEY_D]) camera.translate(RIGHT, dt * 5);
            if (sample_input::down[GLFW_KEY_Q]) camera.Position.y -= dt * 5;
            if (sample_input::down[GLFW_KEY_E]) camera.Position.y += dt * 5;
            if (sample_input::pressed[GLFW_KEY_R]) camera = Camera({-9,6,13}, {0,1,0}, -56,-18);
            if (sample_input::pressed[GLFW_KEY_T]) mode = (mode + 1) % 3;
            if (sample_input::pressed[GLFW_KEY_SPACE]) shadows = !shadows;
            if (sample_input::pressed[GLFW_KEY_N]) sampleIndex = (sampleIndex + 1) % 3;
            if (sample_input::pressed[GLFW_KEY_M]) resolutionIndex = (resolutionIndex + 1) % 3;
            if (sample_input::pressed[GLFW_KEY_L]) alternateLight = !alternateLight;
            if (sample_input::pressed[GLFW_KEY_F]) panels = !panels;
            if (sample_input::pressed[GLFW_KEY_V]) attachment = (attachment + 1) % 4;
            if (sample_input::pressed[GLFW_KEY_LEFT_BRACKET]) radius = std::max(0.05f, radius - 0.05f);
            if (sample_input::pressed[GLFW_KEY_RIGHT_BRACKET]) radius = std::min(0.65f, radius + 0.05f);
            if (sample_input::pressed[GLFW_KEY_MINUS]) gain = std::max(0.0f, gain - 0.25f);
            if (sample_input::pressed[GLFW_KEY_EQUAL]) gain = std::min(6.0f, gain + 0.25f);

            // Hidden GPU test drives the same renderer through the public options.
            if (smoke)
            {
                if (frame == 0) { panels = false; mode = 1; }
                if (frame == 1) mode = 0;
                if (frame == 2) mode = 2;
                if (frame == 3) gain = 0;
                if (frame == 4) { gain = 1; alternateLight = true; }
                if (frame == 5) { alternateLight = false; resolutionIndex = 2; }
                if (frame == 6) resolutionIndex = 0;
                if (frame == 7) { resolutionIndex = 1; mode = 1; shadows = false; }
                if (frame == 8) shadows = true;
                if (frame >= 9 && frame <= 12)
                {
                    panels = true; mode = 0; attachment = frame - 9;
                    sampleIndex = (frame - 9) % 3;
                }
                if (frame == 13) { glfwSetWindowSize(window, 960, 640); panels = false; radius = 0.2f; gain = 2; }
                if (frame == 14) camera.Position.x += 1;
                if (frame == 15)
                {
                    camera = Camera({-9,6,13}, {0,1,0}, -56,-18);
                    panels = true; radius = 0.35f; gain = 1; sampleIndex = 2;
                }
            }
            int width = 0, height = 0;
            glfwGetFramebufferSize(window, &width, &height);
            if (width <= 0 || height <= 0) { glfwWaitEventsTimeout(0.05); continue; }
            const int size = Resolutions[resolutionIndex], count = SampleCounts[sampleIndex];
            const float projectedTexelArea = 4 * LightExtent * LightExtent / (size * size);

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

            // 2. Deterministic equal-area disk samples, rebuilt for each count.
            // --------------------------------------------------------------
            if (uploadedSamples != count)
            {
                std::array<float, MaxSamples * 2> samples{};
                for (int i = 0; i < count; ++i)
                {
                    const float r = std::sqrt((i + 0.5f) / count);
                    const float angle = i * 2.39996323f; // Golden angle.
                    samples[2*i] = r * std::cos(angle);
                    samples[2*i+1] = r * std::sin(angle);
                }
                sceneShader.use();
                glUniform2fv(glGetUniformLocation(sceneShader.ID, "diskSamples[0]"), count, samples.data());
                uploadedSamples = count;
            }

            // 3. Render light-visible surfaces into depth, position, normal, flux.
            // -----------------------------------------------------------------
            const glm::vec3 lightDirection = glm::normalize(alternateLight ? glm::vec3(0.7f,1,0.65f) : glm::vec3(-1,1.2f,0.3f));
            const glm::vec3 target(0, 1.5f, 0);
            const glm::mat4 lightMatrix = glm::ortho(-LightExtent, LightExtent, -LightExtent, LightExtent, LightNear, LightFar)
                * glm::lookAt(target + lightDirection * 14.0f, target, glm::vec3(0,1,0));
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

            if (smoke && (frame == 0 || frame == 4 || frame == 5 || frame == 6))
            {
                const double flux = validateRsm(textures, size);
                if (frame == 0) referenceFlux = flux;
                if (frame == 4) require(std::abs(flux / referenceFlux - 1) > 0.01, "Smoke: changing the light did not update flux");
                if (frame == 5 || frame == 6)
                    require(std::abs(flux / referenceFlux - 1) < 0.05, "Smoke: reflected power changed with RSM resolution");
            }

            // 4. Shade the camera view: PCF direct shadows + diffuse RSM gather.
            // ---------------------------------------------------------------
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, width, height);
            glClearColor(0.025f, 0.03f, 0.045f, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            const int panelWidth = panels ? std::min(width / 3, 340) : 0;
            const int sceneWidth = width - panelWidth;
            glViewport(0, 0, sceneWidth, height);
            for (int i = 0; i < 4; ++i)
            {
                glActiveTexture(GL_TEXTURE0 + i);
                glBindTexture(GL_TEXTURE_2D, textures[i]);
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
            sceneShader.setFloat("shadowTexelDepth", (2 * LightExtent / size) / (LightFar - LightNear));
            renderScene(sceneShader);

            // Compare actual rendered images before any text/debug overlays.
            if (smoke && frame <= 8)
            {
                const double energy = imageEnergy(readFrame(width, height));
                if (frame == 0) directEnergy = energy;
                if (frame == 1) require(energy > directEnergy + 0.5, "Smoke: indirect gather did not brighten the image");
                if (frame == 2) indirectEnergy = energy;
                if (frame == 3) require(indirectEnergy > energy + 0.5, "Smoke: indirect gain did not affect the image");
                if (frame == 7) unshadowedEnergy = energy;
                if (frame == 8) require(unshadowedEnergy > energy + 0.1, "Smoke: direct shadow comparison did not affect the image");
            }

            // 5. Inspect RSM records alongside the scene, then draw shared help.
            // ---------------------------------------------------------------
            glDisable(GL_DEPTH_TEST);
            if (panels)
            {
                const int side = std::max(1, std::min(panelWidth - 20, height - 160));
                glViewport(sceneWidth + 10, std::max(0, height - side - 100), side, side);
                debugShader.use();
                debugShader.setInt("attachment", attachment);
                debugShader.setFloat("projectedTexelArea", projectedTexelArea);
                glBindVertexArray(emptyVAO);
                glDrawArrays(GL_TRIANGLES, 0, 3);
            }
            glViewport(0, 0, width, height);
            std::ostringstream activity;
            activity.precision(2);
            activity << std::fixed << modes[mode] << " | RSM " << size << " | samples " << count
                     << " | radius " << radius << " | gain " << gain << " | shadows " << (shadows ? "on" : "off");
            if (textReady && (!smoke || frame >= 9))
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
                    label("RSM debug (V)", sceneWidth + 12.0f, 48);
                    label(attachments[attachment], sceneWidth + 12.0f, 76, std::min(0.75f, panelWidth / 450.0f));
                }
                glDisable(GL_BLEND);
            }
            if (!smoke || frame >= 9) sample_help::render(42);
            glEnable(GL_DEPTH_TEST);
            if (smoke) require(glGetError() == GL_NO_ERROR, "Smoke: OpenGL error");
            if (now >= nextTitle)
            {
                glfwSetWindowTitle(window, ("Reflective Shadow Mapping | " + activity.str()).c_str());
                nextTitle = now + 0.25;
            }
            if (smoke && frame == 15)
            {
                if (!capturePath.empty()) capture(capturePath, width, height);
                std::cout << "SMOKE PASS: RSM records, resolution-invariant flux, direct/indirect/gain and shadow comparisons, "
                             "light changes, all sample counts/debug views, camera movement and resize.\n";
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            else if (!smoke && !capturePath.empty() && frame == 30) capture(capturePath, width, height);
            glfwSwapBuffers(window);
            ++frame;
        }

        // Release GL resources while the context is still current.
        text.release();
        sample_help::shutdown();
        glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
        glDeleteFramebuffers(1, &rsmFBO);
        glDeleteVertexArrays(1, &emptyVAO);
        glDeleteVertexArrays(1, &cubeVAO);
        glDeleteBuffers(1, &cubeVBO);
        for (GLuint program : {rsmShader.ID, sceneShader.ID, debugShader.ID}) glDeleteProgram(program);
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
void mouseCallback(GLFWwindow *window, double x, double y)
{
    const bool down = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    if (down && dragging)
        camera.ProcessMouseMovement(static_cast<float>(x-lastMouseX), static_cast<float>(lastMouseY-y));
    dragging = down;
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

// GPU readback validates real rasterized records, not just framebuffer setup.
double validateRsm(const std::array<GLuint, 4> &textures, int size)
{
    const size_t texels = static_cast<size_t>(size) * size;
    std::vector<float> depth(texels), position(texels * 4), normal(texels * 4), flux(texels * 4);
    const std::array<float *, 4> data = {depth.data(), position.data(), normal.data(), flux.data()};
    for (int i = 0; i < 4; ++i)
    {
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        glGetTexImage(GL_TEXTURE_2D, 0, i == 0 ? GL_DEPTH_COMPONENT : GL_RGBA, GL_FLOAT, data[i]);
    }
    size_t valid = 0, empty = 0;
    double power = 0;
    for (size_t i = 0; i < texels; ++i)
    {
        require(std::isfinite(depth[i]) && depth[i] >= 0 && depth[i] <= 1, "Smoke: invalid RSM depth");
        for (int c = 0; c < 4; ++c)
        {
            require(std::isfinite(position[4*i+c]) && std::isfinite(normal[4*i+c]) && std::isfinite(flux[4*i+c]),
                    "Smoke: nonfinite RSM record");
            require(flux[4*i+c] >= 0, "Smoke: negative reflected flux");
        }
        if (position[4*i+3] > 0)
        {
            ++valid;
            const glm::vec3 n(normal[4*i], normal[4*i+1], normal[4*i+2]);
            require(std::abs(glm::length(n) - 1) < 0.01f, "Smoke: nonunit RSM normal");
            require(depth[i] < 1 && normal[4*i+3] == 1 && flux[4*i+3] == 1, "Smoke: inconsistent RSM records");
            power += flux[4*i] + flux[4*i+1] + flux[4*i+2];
        }
        else
        {
            ++empty;
            require(depth[i] == 1 && flux[4*i] == 0 && flux[4*i+1] == 0 && flux[4*i+2] == 0,
                    "Smoke: empty RSM texels were not cleared");
        }
    }
    require(valid > texels / 20 && empty > 0 && power > 1, "Smoke: RSM contains no useful scene data");
    std::cout << "RSM " << size << ": " << valid << " valid texels, summed reflected flux " << power << '\n';
    return power;
}

std::vector<unsigned char> readFrame(int width, int height)
{
    std::vector<unsigned char> rgb(static_cast<size_t>(width) * height * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    return rgb;
}
double imageEnergy(const std::vector<unsigned char> &pixels)
{
    return std::accumulate(pixels.begin(), pixels.end(), 0.0) / pixels.size();
}
void capture(const std::string &path, int width, int height)
{
    const auto rgb = readFrame(width, height);
    std::ofstream out(path, std::ios::binary);
    require(static_cast<bool>(out), "Could not open capture file");
    out << "P6\n" << width << ' ' << height << "\n255\n";
    for (int y = height - 1; y >= 0; --y)
        out.write(reinterpret_cast<const char *>(rgb.data() + static_cast<size_t>(y) * width * 3), width * 3);
    require(static_cast<bool>(out), "Could not write capture file");
}
} // namespace
