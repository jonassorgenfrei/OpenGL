/*
    Virtual Point Lights (Instant Radiosity)

    Trace particles from a point source once. Each first hit becomes a
    secondary light with its own direction, reflected color and shadow map.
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
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
constexpr int MaxParticles = 192;
constexpr int ShadowSize = 256;
constexpr float FarPlane = 20.0f;

struct Box
{
    glm::vec3 center, size, color;
};

struct Light
{
    // Each vec3 starts on a 16-byte boundary in the shader's std140 block.
    alignas(16) glm::vec3 position;
    alignas(16) glm::vec3 normal;
    alignas(16) glm::vec3 intensity;
};

const Camera initialCamera({0, 3, 10}, {0, 1, 0}, -90, -3);
Camera camera = initialCamera;
double lastMouseX = 0, lastMouseY = 0;
int activeMouseButton = -1;
int mode = 0;
bool vplShadows = true, showLights = false;
bool softenVPLs = true;
int radiusTenths = 8; // Integer steps keep the displayed and shader values in sync.
GLuint cubeVAO = 0, cubeVBO = 0;
std::vector<Box> sceneObjects;

void processInput(GLFWwindow *window);
void mouse_callback(GLFWwindow *window, double x, double y);
void scroll_callback(GLFWwindow *, double, double y);
std::vector<Light> createLights(int particleCount);
void renderScene(const Shader &shader);
void require(bool condition, const char *message);
} // namespace

int main()
{
    GLFWwindow *window = nullptr;
    try
    {
        // glfw: initialize, create the window, and load OpenGL functions
        // -----------------------------------------------------------
        require(glfwInit() == GLFW_TRUE, "Could not initialize GLFW");
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
        window = glfwCreateWindow(1280, 800, "Virtual Point Lights", nullptr, nullptr);
        require(window != nullptr, "Could not create OpenGL 4.1 window");
        glfwMakeContextCurrent(window);
        require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0,
                "Could not load OpenGL functions");
        glfwSwapInterval(1);
        glfwSetFramebufferSizeCallback(window, sample_window::framebuffer_size_callback);
        icon(window);
        std::cout << "OpenGL: " << glGetString(GL_VERSION) << " | " << glGetString(GL_RENDERER) << '\n';
        glfwSetCursorPosCallback(window, mouse_callback);
        glfwSetScrollCallback(window, scroll_callback);
        sample_help::initialize(window, {{"Esc", "Exit sample"}, {"Alt + LMB", "Rotate camera"},
            {"Alt + MMB", "Pan camera"}, {"Alt + RMB", "Dolly camera"},
            {"Mouse wheel", "Zoom camera"}, {"R", "Reset camera"},
            {"T", "Combined / direct only / indirect only"},
            {"Space", "Toggle shadows from virtual lights"},
            {"A", "Toggle softened / original VPL falloff"},
            {"Q / E", "Decrease / increase softening radius"},
            {"L", "Show / hide light positions"}});

        // Build and configure the shaders.
        // --------------------------------
        Shader sceneShader(FileSystem::getSamplePath("shader/scene.vert").c_str(),
                           FileSystem::getSamplePath("shader/scene.frag").c_str());
        Shader depthShader(FileSystem::getSamplePath("shader/depth.vert").c_str(),
                           FileSystem::getSamplePath("shader/depth.frag").c_str());
        for (GLuint program : {sceneShader.ID, depthShader.ID})
        {
            GLint linked = GL_FALSE;
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            require(linked == GL_TRUE, "Could not link sample shader");
        }
        // Set up cube geometry and the static scene.
        // -----------------------------------------
        std::vector<float> vertices;
        const std::array<glm::vec3, 6> normals = {{{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}}};
        const int corners[] = {0,1,2,0,2,3};
        for (const auto &n : normals)
        {
            const glm::vec3 u = std::abs(n.y) > 0.5f ? glm::vec3(1,0,0) : glm::normalize(glm::cross(glm::vec3(0,1,0), n));
            const glm::vec3 v = glm::cross(n, u);
            const std::array<glm::vec3,4> face = {{n-u-v, n+u-v, n+u+v, n-u+v}};
            for (int corner : corners)
            {
                const glm::vec3 p = face[corner] * 0.5f;
                vertices.insert(vertices.end(), {p.x,p.y,p.z,n.x,n.y,n.z});
            }
        }
        glGenVertexArrays(1, &cubeVAO);
        glGenBuffers(1, &cubeVBO);
        glBindVertexArray(cubeVAO);
        glBindBuffer(GL_ARRAY_BUFFER, cubeVBO);
        glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STATIC_DRAW);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6*sizeof(float), nullptr);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6*sizeof(float), reinterpret_cast<void *>(3*sizeof(float)));
        glEnableVertexAttribArray(1);

        // The open front lets us see inside. Particles escaping there carry
        // energy away, so they will not create virtual lights.
        const glm::vec3 white(0.78f);
        sceneObjects = {
            {{0,-0.1f,0}, {6,0.2f,6}, white},
            {{0,5.1f,0}, {6,0.2f,6}, white},
            {{0,2.5f,-3.1f}, {6,5,0.2f}, white},
            {{-3.1f,2.5f,0}, {0.2f,5,6}, {0.85f,0.08f,0.04f}},
            {{ 3.1f,2.5f,0}, {0.2f,5,6}, {0.06f,0.65f,0.22f}},
            {{-1.1f,0.7f,0.8f}, {1.5f,1.4f,1.5f}, white},
            {{ 1.1f,1.5f,-0.9f}, {1.4f,3,1.5f}, white}
        };

        // 1. Precompute one bounce and store one depth cubemap per light.
        // -------------------------------------------------------------
        // Each cubemap occupies six layers. Reserve one for the primary
        // source and reduce the particle budget on smaller GPUs.
        GLint maxLayers = 0;
        glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &maxLayers);
        const int particleCount = std::min(MaxParticles, maxLayers / 6 - 1);
        const auto lights = createLights(particleCount);
        std::cout << lights.size()-1 << " virtual point lights from " << particleCount << " particles\n";
        GLuint shadowMaps, depthFBO;
        glGenTextures(1, &shadowMaps);
        glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, shadowMaps);
        glTexImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 0, GL_DEPTH_COMPONENT24, ShadowSize, ShadowSize,
                     static_cast<GLsizei>(6 * lights.size()), 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        glGenFramebuffers(1, &depthFBO);
        glBindFramebuffer(GL_FRAMEBUFFER, depthFBO);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        glEnable(GL_DEPTH_TEST);
        glViewport(0, 0, ShadowSize, ShadowSize);
        // Every object is a closed box. Store its exit surface so a sloping
        // entry face cannot shadow itself between neighboring depth texels.
        glEnable(GL_CULL_FACE);
        glCullFace(GL_FRONT);
        depthShader.use();
        depthShader.setFloat("farPlane", FarPlane);
        const auto projection = glm::perspective(glm::radians(90.0f), 1.0f, 0.01f, FarPlane);
        // Cubemap faces follow the same +X,-X,+Y,-Y,+Z,-Z order as normals.
        const glm::vec3 up[] = {{0,-1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}, {0,-1,0}, {0,-1,0}};
        for (int i = 0; i < static_cast<int>(lights.size()); ++i)
        {
            const auto &p = lights[i].position;
            depthShader.setVec3("lightPos", p);
            for (int face = 0; face < 6; ++face)
            {
                glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowMaps, 0, 6*i + face);
                require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                        "Incomplete shadow framebuffer");
                glClear(GL_DEPTH_BUFFER_BIT);
                depthShader.setMat4("lightSpace", projection * glm::lookAt(p, p + normals[face], up[face]));
                renderScene(depthShader);
            }
        }
        glCullFace(GL_BACK);
        glDisable(GL_CULL_FACE);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        // 2. Upload the static light data. Index zero is the primary source.
        // ----------------------------------------------------------------
        sceneShader.use();
        sceneShader.setInt("shadowMaps", 0);
        sceneShader.setFloat("farPlane", FarPlane);
        sceneShader.setInt("lightCount", static_cast<int>(lights.size()));

        // A uniform buffer keeps the larger set out of the default fragment
        // uniforms. Allocate the whole block, then upload only the actual hits.
        static_assert(sizeof(Light) == 48, "Light must match the std140 layout");
        GLuint lightBuffer;
        glGenBuffers(1, &lightBuffer);
        glBindBuffer(GL_UNIFORM_BUFFER, lightBuffer);
        glBufferData(GL_UNIFORM_BUFFER, (MaxParticles + 1) * sizeof(Light), nullptr, GL_STATIC_DRAW);
        glBufferSubData(GL_UNIFORM_BUFFER, 0, lights.size() * sizeof(Light), lights.data());
        glUniformBlockBinding(sceneShader.ID, glGetUniformBlockIndex(sceneShader.ID, "LightBlock"), 0);
        glBindBufferBase(GL_UNIFORM_BUFFER, 0, lightBuffer);

        // 3. Only the camera changes. Reuse all shadow maps every frame.
        // --------------------------------------------------------------
        while (!glfwWindowShouldClose(window))
        {
            processInput(window);
            int width, height;
            glfwGetFramebufferSize(window, &width, &height);
            if (width <= 0 || height <= 0) { glfwWaitEventsTimeout(0.05); continue; }

            glViewport(0, 0, width, height);
            glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, shadowMaps);
            sceneShader.use();
            sceneShader.setMat4("projection", glm::perspective(glm::radians(camera.Zoom),
                                static_cast<float>(width)/height, 0.05f, 100.0f));
            sceneShader.setMat4("view", camera.GetViewMatrix());
            sceneShader.setInt("mode", mode);
            sceneShader.setBool("vplShadows", vplShadows);
            sceneShader.setBool("softenVPLs", softenVPLs);
            sceneShader.setFloat("vplRadius", radiusTenths / 10.0f);
            sceneShader.setBool("marker", false);
            renderScene(sceneShader);

            // Draw the markers last so they never cast shadows.
            if (showLights)
            {
                sceneShader.setBool("marker", true);
                for (const auto &light : lights)
                {
                    const auto model = glm::translate(glm::mat4(1), light.position);
                    sceneShader.setMat4("model", glm::scale(model, glm::vec3(0.08f)));
                    sceneShader.setVec3("baseColor", glm::normalize(light.intensity));
                    glDrawArrays(GL_TRIANGLES, 0, 36);
                }
            }
            const char *modes[] = {"Combined", "Direct only", "Indirect only"};
            sample_help::render(0, {
                std::string("T: ") + modes[mode],
                std::to_string(lights.size() - 1) + " VPLs from " + std::to_string(particleCount) + " particles",
                softenVPLs ? "A: Softened VPLs   Q/E: Radius " + std::to_string(radiusTenths / 10)
                              + "." + std::to_string(radiusTenths % 10)
                           : "A: Original VPLs (clamped inverse square)",
                std::string("Space: VPL shadows ") + (vplShadows ? "on" : "off")
            });
            glEnable(GL_DEPTH_TEST);
            glfwSwapBuffers(window);
        }

        glDeleteBuffers(1, &lightBuffer);
        glDeleteTextures(1, &shadowMaps);
        glDeleteFramebuffers(1, &depthFBO);
        glDeleteVertexArrays(1, &cubeVAO);
        glDeleteBuffers(1, &cubeVBO);
        glDeleteProgram(sceneShader.ID);
        glDeleteProgram(depthShader.ID);
        sample_help::shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Virtual point lights: " << error.what() << '\n';
        if (window) { sample_help::shutdown(); glfwDestroyWindow(window); }
        glfwTerminate();
        return 1;
    }
}

namespace
{
// Process keyboard input once per frame, like the other lighting examples.
// pressed[] toggles settings only on a key-down edge; camera gestures use callbacks.
void processInput(GLFWwindow *window)
{
    sample_input::poll(window); // Poll events, update key states, and handle Esc.
    if (sample_input::pressed[GLFW_KEY_R])
    {
        camera = initialCamera;
        activeMouseButton = -1;
    }
    if (sample_input::pressed[GLFW_KEY_T]) mode = (mode + 1) % 3;
    if (sample_input::pressed[GLFW_KEY_SPACE]) vplShadows = !vplShadows;
    if (sample_input::pressed[GLFW_KEY_L]) showLights = !showLights;
    if (sample_input::pressed[GLFW_KEY_A]) softenVPLs = !softenVPLs;
    if (softenVPLs)
    {
        if (sample_input::pressed[GLFW_KEY_Q]) radiusTenths = std::max(4, radiusTenths - 1);
        if (sample_input::pressed[GLFW_KEY_E]) radiusTenths = std::min(20, radiusTenths + 1);
    }
}

void mouse_callback(GLFWwindow *window, double x, double y)
{
    int button = -1;
    if (glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS)
    {
        if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS)
            button = GLFW_MOUSE_BUTTON_LEFT;
        else if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS)
            button = GLFW_MOUSE_BUTTON_MIDDLE;
        else if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS)
            button = GLFW_MOUSE_BUTTON_RIGHT;
    }
    // Seed the cursor position at the start of a gesture or when switching
    // buttons, so a new drag never reuses a delta from the previous gesture.
    if (button != activeMouseButton)
    {
        activeMouseButton = button;
        lastMouseX = x;
        lastMouseY = y;
        return;
    }
    if (button < 0) return;

    const float xoffset = static_cast<float>(x - lastMouseX);
    const float yoffset = static_cast<float>(lastMouseY - y); // Cursor Y points down.
    lastMouseX = x;
    lastMouseY = y;
    if (button == GLFW_MOUSE_BUTTON_LEFT)
        camera.rotate(xoffset, yoffset);
    else if (button == GLFW_MOUSE_BUTTON_MIDDLE)
    {
        camera.translate(LEFT, xoffset * 0.05f);
        camera.translate(DOWN, yoffset * 0.05f);
    }
    else if (button == GLFW_MOUSE_BUTTON_RIGHT)
        camera.translate(FORWARD, xoffset * 0.05f);
}
void scroll_callback(GLFWwindow *, double, double y) { camera.ProcessMouseScroll(static_cast<float>(y)); }

std::vector<Light> createLights(int particleCount)
{
    const glm::vec3 source(0, 4.1f, 0.5f);
    const glm::vec3 intensity(14.0f);
    std::vector<Light> lights = {{source, glm::vec3(0), intensity}};

    // A Fibonacci sphere spreads equal-power particles in all directions.
    // Uniform height gives equal-area bands; the golden angle staggers them.
    for (int i = 0; i < particleCount; ++i)
    {
        const float y = 1.0f - 2.0f * (i + 0.5f) / particleCount;
        const float radius = std::sqrt(1.0f - y*y);
        const float angle = i * 2.39996323f;
        const glm::vec3 ray(radius * std::cos(angle), y, radius * std::sin(angle));

        // For each axis, test the box face pointing toward the source.
        // Keep only the nearest hit: a particle cannot pass through a block
        // and deposit its power on the wall behind it as well.
        float nearest = FarPlane;
        glm::vec3 normal(0), albedo(0);
        for (const auto &box : sceneObjects)
        {
            const glm::vec3 halfSize = box.size * 0.5f;
            for (int axis = 0; axis < 3; ++axis)
            {
                if (std::abs(ray[axis]) < 0.00001f) continue;
                const float sign = ray[axis] > 0 ? -1.0f : 1.0f;
                const float plane = box.center[axis] + sign * halfSize[axis];
                const float t = (plane - source[axis]) / ray[axis];
                if (t <= 0 || t >= nearest) continue;
                const glm::vec3 offset = glm::abs(source + t * ray - box.center);
                const int u = (axis + 1) % 3, v = (axis + 2) % 3;
                if (offset[u] > halfSize[u] || offset[v] > halfSize[v]) continue;

                nearest = t;
                normal = glm::vec3(0);
                normal[axis] = sign;
                albedo = box.color;
            }
        }
        if (nearest == FarPlane) continue;

        // Each particle carries 4*pi*I/N. A diffuse surface reflects albedo
        // times that power with a cosine distribution normalized by pi.
        // Hit density already accounts for incidence angle and distance.
        const glm::vec3 hit = source + nearest * ray;
        lights.push_back({hit + 0.02f * normal, normal, albedo * intensity * (4.0f / particleCount)});
    }
    return lights;
}

void renderScene(const Shader &shader)
{
    glBindVertexArray(cubeVAO);
    for (const auto &object : sceneObjects)
    {
        shader.setMat4("model", glm::scale(glm::translate(glm::mat4(1), object.center), object.size));
        shader.setVec3("baseColor", object.color);
        glDrawArrays(GL_TRIANGLES, 0, 36);
    }
}

void require(bool condition, const char *message)
{
    if (!condition) throw std::runtime_error(message);
}

} // namespace
