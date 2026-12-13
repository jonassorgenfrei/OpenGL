/*
    Virtual / adaptive shadow mapping

    Camera feedback -> weighted page requests -> bounded cached depth pages ->
    page-table lookup with coarser fallback. Each sample owns its shaders and
    render loop; camera, paths, input, window and help follow the shared modules.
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
#include "virtual_shadow_map.h"

#include <array>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
Camera camera({12, 9, 16}, {0, 1, 0}, -125, -22);
double lastMouseX = 0, lastMouseY = 0;
bool dragging = false;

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

Shader loadShader(const char *vertex, const char *fragment)
{
    Shader shader(FileSystem::getSamplePath(std::string("shader/") + vertex).c_str(),
                  FileSystem::getSamplePath(std::string("shader/") + fragment).c_str());
    GLint linked = GL_FALSE;
    glGetProgramiv(shader.ID, GL_LINK_STATUS, &linked);
    if (!linked)
        throw std::runtime_error(std::string("Could not link shader: ") + fragment);
    return shader;
}

struct Object { glm::mat4 model; glm::vec3 color; };

class Scene
{
public:
    GLuint vao = 0, vbo = 0;
    std::vector<Object> objects;

    void initialize()
    {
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
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STATIC_DRAW);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6*sizeof(float), nullptr);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6*sizeof(float), reinterpret_cast<void *>(3*sizeof(float)));
        glEnableVertexAttribArray(1);
        auto box = [&](glm::vec3 center, glm::vec3 scale, glm::vec3 color) {
            objects.push_back({glm::scale(glm::translate(glm::mat4(1), center), scale), color});
        };
        box({0,-0.3f,0}, {48,0.6f,48}, {0.62f,0.67f,0.72f});
        for (int z = -3; z <= 3; ++z)
            for (int x = -3; x <= 3; ++x)
            {
                const float h = 1.0f + static_cast<float>((x*x+z*z+3) % 5) * 0.6f;
                box({x*5.0f,h*0.5f,z*5.0f}, {1.1f,h,1.1f},
                    {0.48f+0.045f*(x+3),0.33f+0.045f*(z+3),0.22f});
            }
        // Thin rails make the resolution change particularly easy to see.
        box({0,3.8f,0}, {10,0.15f,0.2f}, {0.18f,0.42f,0.65f});
        box({-4.5f,1.9f,0}, {0.18f,3.8f,0.18f}, {0.18f,0.42f,0.65f});
        box({4.5f,1.9f,0}, {0.18f,3.8f,0.18f}, {0.18f,0.42f,0.65f});
    }

    void draw(const Shader &shader) const
    {
        glBindVertexArray(vao);
        for (const auto &object : objects)
        {
            shader.setMat4("model", object.model);
            shader.setVec3("baseColor", object.color);
            glDrawArrays(GL_TRIANGLES, 0, 36);
        }
    }
    void destroy() { glDeleteVertexArrays(1, &vao); glDeleteBuffers(1, &vbo); }
};

// Small camera-space feedback target. Its depth buffer selects visible receivers;
// the floating-point color attachment stores light UV and requested mip.
class Feedback
{
public:
    GLuint framebuffer = 0, color = 0, depth = 0;
    int width = 0, height = 0;
    std::vector<glm::vec4> pixels;

    void resize(int viewWidth, int viewHeight)
    {
        const double scale = std::min(1.0, 320.0/std::max(viewWidth, viewHeight));
        const int w = std::max(1, static_cast<int>(std::round(viewWidth*scale)));
        const int h = std::max(1, static_cast<int>(std::round(viewHeight*scale)));
        if (w == width && h == height) return;
        width = w;
        height = h;
        pixels.resize(static_cast<size_t>(w)*h);
        if (!framebuffer)
        {
            glGenFramebuffers(1, &framebuffer);
            glGenTextures(1, &color);
            glGenRenderbuffers(1, &depth);
        }
        glBindTexture(GL_TEXTURE_2D, color);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindRenderbuffer(GL_RENDERBUFFER, depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Shadow feedback framebuffer is incomplete");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    void destroy()
    {
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteTextures(1, &color);
        glDeleteRenderbuffers(1, &depth);
    }
};

void require(bool condition, const char *message)
{
    if (!condition) throw std::runtime_error(message);
}

void validateGpuCache(const virtual_shadow::Cache &cache)
{
    std::array<int, virtual_shadow::VirtualPages * virtual_shadow::TableHeight> table{};
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, cache.table);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED_INTEGER, GL_INT, table.data());
    for (const auto &page : cache.pages)
        require(table[(virtual_shadow::rowOffset(page.mip)+page.y)*virtual_shadow::VirtualPages+page.x] == page.slot+1,
                "Smoke: GPU page table differs from CPU ownership");
    std::vector<float> depth(virtual_shadow::PageSize * virtual_shadow::PageSize * virtual_shadow::Capacity);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, cache.depth);
    glGetTexImage(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
    const auto rootEnd = depth.begin() + virtual_shadow::PageSize*virtual_shadow::PageSize;
    require(*std::min_element(depth.begin(), rootEnd) < 0.99f, "Smoke: root fallback has no rendered geometry");
}

void capture(const std::string &path, int width, int height)
{
    std::vector<unsigned char> rgb(static_cast<size_t>(width)*height*3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    std::ofstream out(path, std::ios::binary);
    require(static_cast<bool>(out), "Could not open capture file");
    out << "P6\n" << width << ' ' << height << "\n255\n";
    for (int y = height-1; y >= 0; --y)
        out.write(reinterpret_cast<const char *>(rgb.data() + static_cast<size_t>(y)*width*3), width*3);
}
} // namespace

int main(int argc, char **argv)
{
    bool smoke = false;
    std::string capturePath;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--smoke-test") smoke = true;
        else if (arg == "--capture" && i+1 < argc) capturePath = argv[++i];
        else { std::cerr << "Usage: Virtual_Shadow_Mapping [--smoke-test] [--capture image.ppm]\n"; return 1; }
    }
    GLFWwindow *window = nullptr;
    try
    {
        // sample_window owns the standard 3.3 context setup. Initialize GLFW
        // first so the optional hidden-window hint is valid and persists.
        require(glfwInit() == GLFW_TRUE, "Could not initialize GLFW");
        if (smoke) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        window = sample_window::create(1280, 800, "Virtual / Adaptive Shadow Mapping");
        require(window != nullptr, "Could not create OpenGL 3.3 window");
        std::cout << "OpenGL: " << glGetString(GL_VERSION) << " | " << glGetString(GL_RENDERER) << '\n';
        glfwSetCursorPosCallback(window, mouseCallback);
        glfwSetScrollCallback(window, scrollCallback);
        sample_help::initialize(window, {{"Esc", "Exit sample"}, {"WASD / Q E", "Move / down and up"},
            {"Hold RMB", "Look around"}, {"Mouse wheel", "Zoom"}, {"R", "Reset camera"},
            {"T", "Adaptive / finest virtual / coarse only"}, {"V", "Color mip levels and fallback"},
            {"F", "Show / hide page table and cache"}, {"N", "Select page-table mip"},
            {"Space", "Pause / resume page streaming"}, {"C", "Invalidate shadow cache"},
            {"B", "Render budget: 1 / 8 / 32 pages"}, {"L", "Change light and invalidate cache"},
            {"[ / ]", "Request finer / coarser shadow detail"}});

        Shader sceneShader = loadShader("scene.vert", "scene.frag");
        Shader feedbackShader = loadShader("scene.vert", "feedback.frag");
        Shader depthShader = loadShader("depth.vert", "depth.frag");
        Shader debugShader = loadShader("debug.vert", "debug.frag");
        for (auto *shader : {&sceneShader, &debugShader})
        {
            shader->use();
            shader->setInt("shadowPages", 0);
            shader->setInt("pageTable", 1);
        }
        Scene scene;
        scene.initialize();
        virtual_shadow::Cache cache;
        cache.initialize();
        Feedback feedback;
        GLuint emptyVao = 0;
        glGenVertexArrays(1, &emptyVao);
        TextRenderer text;
        const bool textReady = text.Load(FileSystem::getPath("content/fonts/GO-Regular.ttf"), 18);

        bool streaming = true, residency = false, panels = true, alternateLight = false;
        int mode = 0, budget = 8, debugMip = 2;
        float lodBias = 0.5f;
        const char *modes[] = {"ADAPTIVE", "FINEST VIRTUAL", "COARSE ONLY"};
        double previous = glfwGetTime(), nextTitle = 0;
        int frame = 0, totalRendered = 0, maxRequested = 0;
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        std::cout << "8192 x 8192 virtual shadow depth (256 MiB at 32F), 64 x 128 x 128 physical pages (4 MiB).\n"
                     "Feedback is reduced-resolution and synchronously read back for the CPU allocator. Press H for controls.\n";

        while (!glfwWindowShouldClose(window))
        {
            sample_input::poll(window);
            const double now = glfwGetTime();
            const float dt = static_cast<float>(std::min(0.1, now-previous));
            previous = now;
            int width, height;
            glfwGetFramebufferSize(window, &width, &height);
            if (width <= 0 || height <= 0) { glfwWaitEventsTimeout(0.05); continue; }

            const float speed = dt * 10;
            if (sample_input::down[GLFW_KEY_W]) camera.translate(FORWARD, speed);
            if (sample_input::down[GLFW_KEY_S]) camera.translate(BACKWARD, speed);
            if (sample_input::down[GLFW_KEY_A]) camera.translate(LEFT, speed);
            if (sample_input::down[GLFW_KEY_D]) camera.translate(RIGHT, speed);
            if (sample_input::down[GLFW_KEY_Q]) camera.Position.y -= speed;
            if (sample_input::down[GLFW_KEY_E]) camera.Position.y += speed;
            if (sample_input::pressed[GLFW_KEY_R]) camera = Camera({12,9,16}, {0,1,0}, -125,-22);
            if (sample_input::pressed[GLFW_KEY_T]) mode = (mode+1)%3;
            if (sample_input::pressed[GLFW_KEY_V]) residency = !residency;
            if (sample_input::pressed[GLFW_KEY_F]) panels = !panels;
            if (sample_input::pressed[GLFW_KEY_N]) debugMip = (debugMip+1)%virtual_shadow::Levels;
            if (sample_input::pressed[GLFW_KEY_SPACE]) streaming = !streaming;
            if (sample_input::pressed[GLFW_KEY_C]) cache.clear();
            if (sample_input::pressed[GLFW_KEY_B]) budget = budget == 1 ? 8 : budget == 8 ? 32 : 1;
            if (sample_input::pressed[GLFW_KEY_L]) { alternateLight = !alternateLight; cache.clear(); }
            if (sample_input::pressed[GLFW_KEY_LEFT_BRACKET]) lodBias = std::max(-2.0f, lodBias-0.5f);
            if (sample_input::pressed[GLFW_KEY_RIGHT_BRACKET]) lodBias = std::min(3.0f, lodBias+0.5f);

            // Exercise a settled view, cache pressure, invalidation with streaming
            // paused, resumed streaming, and the coarse comparison on real GL.
            if (smoke)
            {
                if (frame == 20) { mode = 1; budget = 32; }
                if (frame == 35) { camera.Position = {-14,7,9}; camera.Yaw = -35; camera.ProcessMouseMovement(0,0); }
                if (frame == 50) { cache.clear(); streaming = false; alternateLight = true; }
                if (frame == 55) { streaming = true; budget = 1; mode = 0; }
                if (frame == 60) glfwSetWindowSize(window, 640, 960);
                if (frame == 65) glfwSetWindowSize(window, 1280, 800);
                if (frame == 70) mode = 2;
                if (frame == 75) { mode = 0; budget = 8; camera = Camera({12,9,16}, {0,1,0}, -125,-22); }
            }

            // Keep the light projection fixed while the camera moves, so cached
            // world regions stay valid. Changing the light invalidates the cache
            // above; animated casters would also need explicit invalidation.
            const glm::vec3 lightDirection = glm::normalize(alternateLight ? glm::vec3(0.6f,1,-0.4f) : glm::vec3(-0.6f,1,0.4f));
            const glm::mat4 lightMatrix = glm::ortho(-38.0f,38.0f,-38.0f,38.0f,1.0f,120.0f) *
                glm::lookAt(lightDirection*60.0f, glm::vec3(0), glm::vec3(0,1,0));
            const int sceneWidth = panels ? std::max(1, width*3/4) : width;
            const glm::mat4 viewProjection = glm::perspective(glm::radians(camera.Zoom),
                static_cast<float>(sceneWidth)/height, 0.1f, 160.0f) * camera.GetViewMatrix();

            // 1. Discover the visible receivers' virtual pages, not just casters
            // inside the camera frustum. Page rendering still includes ALL casters.
            glActiveTexture(GL_TEXTURE0);
            feedback.resize(sceneWidth, height);
            glBindFramebuffer(GL_FRAMEBUFFER, feedback.framebuffer);
            glViewport(0, 0, feedback.width, feedback.height);
            glClearColor(0,0,0,0);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            feedbackShader.use();
            feedbackShader.setMat4("viewProjection", viewProjection);
            feedbackShader.setMat4("lightMatrix", lightMatrix);
            feedbackShader.setVec2("derivativeScale", static_cast<float>(feedback.width)/sceneWidth,
                                  static_cast<float>(feedback.height)/height);
            feedbackShader.setFloat("lodBias", lodBias);
            feedbackShader.setInt("mode", mode);
            scene.draw(feedbackShader);
            // This readback waits for feedback rendering to finish. Keeping the
            // allocator on the CPU makes paging easy to inspect, at the cost of
            // a GPU/CPU stall; a production renderer can allocate on the GPU.
            glReadPixels(0, 0, feedback.width, feedback.height, GL_RGBA, GL_FLOAT, feedback.pixels.data());
            cache.request(feedback.pixels);

            // 2. Render only newly admitted pages, using a cropped light frustum.
            // Static cached pages are retained. The root bypasses the detail budget.
            depthShader.use();
            cache.update(budget, streaming, [&](const glm::mat4 &crop) {
                depthShader.setMat4("viewProjection", crop*lightMatrix);
                scene.draw(depthShader);
            });
            totalRendered += cache.rendered;
            maxRequested = std::max(maxRequested, cache.requested);

            // 3. Translate virtual addresses through the table in the lighting pass.
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, width, height);
            glClearColor(0.035f,0.045f,0.065f,1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glViewport(0, 0, sceneWidth, height);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D_ARRAY, cache.depth);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, cache.table);
            sceneShader.use();
            sceneShader.setMat4("viewProjection", viewProjection);
            sceneShader.setMat4("lightMatrix", lightMatrix);
            sceneShader.setVec3("lightDirection", lightDirection);
            sceneShader.setInt("mode", mode);
            sceneShader.setBool("residency", residency);
            sceneShader.setFloat("lodBias", lodBias);
            scene.draw(sceneShader);

            glDisable(GL_DEPTH_TEST);
            if (panels)
            {
                debugShader.use();
                debugShader.setInt("debugMip", debugMip);
                glUniform1iv(glGetUniformLocation(debugShader.ID, "owners"), virtual_shadow::Capacity, cache.owners.data());
                glBindVertexArray(emptyVao);
                const int size = std::max(1, std::min(width-sceneWidth-20, (height-160)/2));
                glViewport(sceneWidth+10, height-60-size, size, size);
                debugShader.setInt("displayMode", 0);
                glDrawArrays(GL_TRIANGLES, 0, 3);
                glViewport(sceneWidth+10, height-110-2*size, size, size);
                debugShader.setInt("displayMode", 1);
                glDrawArrays(GL_TRIANGLES, 0, 3);
            }
            glViewport(0, 0, width, height);
            std::ostringstream activity;
            activity << modes[mode] << (streaming ? " | streaming" : " | paused") << " | resident " << cache.resident()
                     << "/64 | requested " << cache.requested << " | pending " << cache.pending << " | rendered "
                     << cache.rendered << " (budget " << budget << ") | evictions " << cache.evictions;
            if (textReady)
            {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                text.setWindowSize(width, height);
                text.RenderBox(0, 0, static_cast<float>(width), 32, {0.025f,0.03f,0.05f,0.88f});
                text.RenderBox(0, height-74.0f, static_cast<float>(sceneWidth), 74, {0.025f,0.03f,0.05f,0.88f});
                auto label = [&](const std::string &line, float x, float y, float scale = 0.8f) {
                    text.RenderText(line, x, y, scale, {0.92f,0.95f,1.0f});
                };
                label(activity.str(), 12, 12, std::min(0.8f, width/1500.0f));
                label("8192 squared virtual depth: 256 MiB | physical depth: 4 MiB | H: controls", 12, height-62.0f);
                label(residency ? "Mip colors: fine green -> coarse purple | orange: missing detail, using fallback"
                                : "T: adaptive / finest virtual / coarse | V: mip colors | Space: pause streaming",
                      12, height-36.0f, std::min(0.8f, sceneWidth/1150.0f));
                if (panels)
                {
                    const int size = std::max(1, std::min(width-sceneWidth-20, (height-160)/2));
                    label("Page table | mip " + std::to_string(debugMip) + " (N)", sceneWidth+10.0f, 35);
                    label("Physical depth pages | 8 x 8", sceneWidth+10.0f, 85.0f+size);
                }
                glDisable(GL_BLEND);
            }
            sample_help::render(42);
            glEnable(GL_DEPTH_TEST);

            if (smoke)
            {
                require(cache.resident() <= virtual_shadow::Capacity, "Smoke: cache exceeded capacity");
                require(feedback.width <= 320 && feedback.height <= 320, "Smoke: unbounded feedback target");
                require(cache.owners[0] == cache.index(6,0,0), "Smoke: root fallback lost");
                for (int s = 0; s < virtual_shadow::Capacity; ++s)
                    if (cache.owners[s] >= 0)
                        require(cache.pages[cache.owners[s]].slot == s, "Smoke: stale page mapping");
                require(cache.rendered <= budget+1, "Smoke: page budget exceeded");
                if (frame == 19) require(cache.rendered == 0, "Smoke: static cache did not settle");
                if (frame == 50) require(cache.resident() == 1 && cache.rendered == 1, "Smoke: invalidation while paused failed");
                if (frame == 54) require(cache.resident() == 1 && cache.rendered == 0, "Smoke: paused cache changed");
                if (frame == 74) require(cache.rendered == 0 && cache.requested == 0, "Smoke: coarse mode requested detail");
                if (frame == 19 || frame == 54 || frame == 94) validateGpuCache(cache);
                require(glGetError() == GL_NO_ERROR, "Smoke: OpenGL error");
            }
            if (now >= nextTitle)
            {
                glfwSetWindowTitle(window, ("Virtual / Adaptive Shadow Mapping | " + activity.str()).c_str());
                nextTitle = now+0.25;
            }
            if (smoke && frame == 94)
            {
                require(totalRendered > 64 && maxRequested > 64 && cache.evictions > 0, "Smoke: paging pressure was not exercised");
                if (!capturePath.empty()) capture(capturePath, width, height);
                std::cout << "SMOKE PASS: " << totalRendered << " page renders, max " << maxRequested
                          << " requests, " << cache.evictions << " evictions; stable reuse, budgets, pause, light invalidation and fallback verified.\n";
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            else if (!smoke && !capturePath.empty() && frame == 30)
                capture(capturePath, width, height);
            glfwSwapBuffers(window);
            ++frame;
        }
        text.release();
        scene.destroy();
        cache.destroy();
        feedback.destroy();
        glDeleteVertexArrays(1, &emptyVao);
        for (GLuint program : {sceneShader.ID, feedbackShader.ID, depthShader.ID, debugShader.ID}) glDeleteProgram(program);
        sample_help::shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Virtual shadow mapping: " << error.what() << '\n';
        if (window) { sample_help::shutdown(); glfwDestroyWindow(window); }
        glfwTerminate();
        return 1;
    }
}
