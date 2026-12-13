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

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
// Software paging uses a small depth array; no full virtual depth image or
// sparse-texture extension is required.
constexpr int PageSize = 128;
// Mip 0 addresses 64 x 64 pages; each next mip halves the grid until mip 6
// covers the whole light projection with one page. Capacity counts physical
// layers, so increasing virtual resolution does not allocate a full depth map.
constexpr int VirtualPages = 64;
constexpr int VirtualSize = PageSize * VirtualPages;
constexpr int Levels = 7;
constexpr int TableHeight = VirtualPages * 2 - 1;
constexpr int Capacity = 64;

struct Page
{
    // (x, y, mip) identifies a virtual region; slot identifies its backing
    // texture-array layer. A negative slot means this region is not resident.
    int x, y, mip, slot = -1;
    unsigned long long lastUsed = 0;
    float demand = 0;
};

struct Object { glm::mat4 model; glm::vec3 color; };

Camera camera({12, 9, 16}, {0, 1, 0}, -125, -22);
double lastMouseX = 0, lastMouseY = 0;
bool dragging = false;
GLuint cubeVAO = 0, cubeVBO = 0;
std::vector<Object> sceneObjects;

// Only input, repeated scene drawing, and diagnostic helpers live below main.
void mouseCallback(GLFWwindow *window, double x, double y);
void scrollCallback(GLFWwindow *, double, double y);
void addBox(glm::vec3 center, glm::vec3 scale, glm::vec3 color);
void renderScene(const Shader &shader);
int rowOffset(int mip);
void require(bool condition, const char *message);
void validateGpuCache(GLuint pageTable, GLuint shadowPages, const std::vector<Page> &pages);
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
        else if (arg == "--capture" && i+1 < argc) capturePath = argv[++i];
        else { std::cerr << "Usage: Virtual_Shadow_Mapping [--smoke-test] [--capture image.ppm]\n"; return 1; }
    }
    GLFWwindow *window = nullptr;
    try
    {
        // glfw: initialize, create the window, and load OpenGL functions
        // -----------------------------------------------------------
        require(glfwInit() == GLFW_TRUE, "Could not initialize GLFW");
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
        if (smoke) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        window = glfwCreateWindow(1280, 800, "Virtual / Adaptive Shadow Mapping", nullptr, nullptr);
        require(window != nullptr, "Could not create OpenGL 3.3 window");
        glfwMakeContextCurrent(window);
        require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0,
                "Could not load OpenGL functions");
        glfwSwapInterval(1);
        glfwSetFramebufferSizeCallback(window, sample_window::framebuffer_size_callback);
        icon(window);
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

        // Build and configure the shaders for feedback, depth, lighting, and debug.
        // -----------------------------------------------------------------------
        Shader sceneShader(FileSystem::getSamplePath("shader/scene.vert").c_str(),
                           FileSystem::getSamplePath("shader/scene.frag").c_str());
        Shader feedbackShader(FileSystem::getSamplePath("shader/scene.vert").c_str(),
                           FileSystem::getSamplePath("shader/feedback.frag").c_str());
        Shader depthShader(FileSystem::getSamplePath("shader/depth.vert").c_str(),
                           FileSystem::getSamplePath("shader/depth.frag").c_str());
        Shader debugShader(FileSystem::getSamplePath("shader/debug.vert").c_str(),
                           FileSystem::getSamplePath("shader/debug.frag").c_str());
        for (GLuint program : {sceneShader.ID, feedbackShader.ID, depthShader.ID, debugShader.ID})
        {
            GLint linked = GL_FALSE;
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            require(linked == GL_TRUE, "Could not link sample shader");
        }
        for (auto *shader : {&sceneShader, &debugShader})
        {
            shader->use();
            shader->setInt("shadowPages", 0);
            shader->setInt("pageTable", 1);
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
        addBox({0,-0.3f,0}, {48,0.6f,48}, {0.62f,0.67f,0.72f});
        for (int z = -3; z <= 3; ++z)
            for (int x = -3; x <= 3; ++x)
            {
                const float h = 1.0f + static_cast<float>((x*x+z*z+3) % 5) * 0.6f;
                addBox({x*5.0f,h*0.5f,z*5.0f}, {1.1f,h,1.1f},
                    {0.48f+0.045f*(x+3),0.33f+0.045f*(z+3),0.22f});
            }
        // Thin rails make the resolution change particularly easy to see.
        addBox({0,3.8f,0}, {10,0.15f,0.2f}, {0.18f,0.42f,0.65f});
        addBox({-4.5f,1.9f,0}, {0.18f,3.8f,0.18f}, {0.18f,0.42f,0.65f});
        addBox({4.5f,1.9f,0}, {0.18f,3.8f,0.18f}, {0.18f,0.42f,0.65f});

        // Build virtual page metadata and its reverse physical-slot mapping.
        // -----------------------------------------------------------------
        std::vector<Page> pages;
        std::array<int, Levels> mipOffsets{};
        // owners[slot] is the virtual page using that physical layer. Eviction
        // invalidates its old page-table entry before assigning a new owner.
        std::array<int, Capacity> owners;
        owners.fill(-1);
        std::array<int, VirtualPages * TableHeight> pageTableEntries{};
        GLuint shadowPages = 0, pageTable = 0, shadowFBO = 0;
        for (int mip = 0; mip < Levels; ++mip)
        {
            mipOffsets[mip] = static_cast<int>(pages.size());
            const int side = VirtualPages >> mip;
            for (int y = 0; y < side; ++y)
                for (int x = 0; x < side; ++x)
                    pages.push_back({x, y, mip});
        }
        const int rootPage = mipOffsets[Levels - 1];

        // Allocate physical depth storage and the integer page table.
        // ----------------------------------------------------------
        glGenTextures(1, &shadowPages);
        glBindTexture(GL_TEXTURE_2D_ARRAY, shadowPages);
        // All layers have the same size, even when they represent different
        // virtual mips. Coarser pages cover more world space per stored texel.
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT32F, PageSize, PageSize, Capacity, 0,
                     GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenTextures(1, &pageTable);
        glBindTexture(GL_TEXTURE_2D, pageTable);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32I, VirtualPages, TableHeight, 0, GL_RED_INTEGER, GL_INT, pageTableEntries.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glGenFramebuffers(1, &shadowFBO);
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowPages, 0, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Virtual shadow depth framebuffer is incomplete");
        for (int layer = 0; layer < Capacity; ++layer)
        {
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowPages, 0, layer);
            glClear(GL_DEPTH_BUFFER_BIT);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        // Camera feedback stores visible receivers' light UV, mip, and validity.
        // Its color/depth storage is resized to match the view inside the loop.
        GLuint feedbackFBO = 0, feedbackColor = 0, feedbackDepth = 0;
        glGenFramebuffers(1, &feedbackFBO);
        glGenTextures(1, &feedbackColor);
        glGenRenderbuffers(1, &feedbackDepth);
        int feedbackWidth = 0, feedbackHeight = 0;
        std::vector<glm::vec4> feedbackPixels;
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
        int rendered = 0, pending = 0, requested = 0, evictions = 0;
        unsigned long long cacheFrame = 0;
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        std::cout << "8192 x 8192 virtual shadow depth (256 MiB at 32F), 64 x 128 x 128 physical pages (4 MiB).\n"
                     "Feedback is reduced-resolution and synchronously read back for the CPU allocator. Press H for controls.\n";

        // Render loop: input -> feedback -> requests -> pages -> table -> lighting.
        // -----------------------------------------------------------------------
        while (!glfwWindowShouldClose(window))
        {
            sample_input::poll(window);
            const double now = glfwGetTime();
            const float dt = static_cast<float>(std::min(0.1, now-previous));
            previous = now;
            int width, height;
            glfwGetFramebufferSize(window, &width, &height);
            if (width <= 0 || height <= 0) { glfwWaitEventsTimeout(0.05); continue; }

            bool invalidateCache = false;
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
            if (sample_input::pressed[GLFW_KEY_N]) debugMip = (debugMip+1)%Levels;
            if (sample_input::pressed[GLFW_KEY_SPACE]) streaming = !streaming;
            if (sample_input::pressed[GLFW_KEY_C]) invalidateCache = true;
            if (sample_input::pressed[GLFW_KEY_B]) budget = budget == 1 ? 8 : budget == 8 ? 32 : 1;
            if (sample_input::pressed[GLFW_KEY_L]) { alternateLight = !alternateLight; invalidateCache = true; }
            if (sample_input::pressed[GLFW_KEY_LEFT_BRACKET]) lodBias = std::max(-2.0f, lodBias-0.5f);
            if (sample_input::pressed[GLFW_KEY_RIGHT_BRACKET]) lodBias = std::min(3.0f, lodBias+0.5f);

            // Exercise a settled view, cache pressure, invalidation with streaming
            // paused, resumed streaming, and the coarse comparison on real GL.
            if (smoke)
            {
                if (frame == 20) { mode = 1; budget = 32; }
                if (frame == 35) { camera.Position = {-14,7,9}; camera.Yaw = -35; camera.ProcessMouseMovement(0,0); }
                if (frame == 50) { invalidateCache = true; streaming = false; alternateLight = true; }
                if (frame == 55) { streaming = true; budget = 1; mode = 0; }
                if (frame == 60) glfwSetWindowSize(window, 640, 960);
                if (frame == 65) glfwSetWindowSize(window, 1280, 800);
                if (frame == 70) mode = 2;
                if (frame == 75) { mode = 0; budget = 8; camera = Camera({12,9,16}, {0,1,0}, -125,-22); }
            }

            if (invalidateCache)
            {
                // Invalidate ownership rather than clearing every depth layer.
                // Old pixels are unreachable, and each reused layer is cleared.
                owners.fill(-1);
                for (auto &page : pages)
                {
                    page.slot = -1;
                    page.lastUsed = 0;
                }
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
            const double feedbackScale = std::min(1.0, 320.0/std::max(sceneWidth, height));
            const int newFeedbackWidth = std::max(1, static_cast<int>(std::round(sceneWidth*feedbackScale)));
            const int newFeedbackHeight = std::max(1, static_cast<int>(std::round(height*feedbackScale)));
            if (newFeedbackWidth != feedbackWidth || newFeedbackHeight != feedbackHeight)
            {
                feedbackWidth = newFeedbackWidth;
                feedbackHeight = newFeedbackHeight;
                feedbackPixels.resize(static_cast<size_t>(feedbackWidth)*feedbackHeight);
                glBindTexture(GL_TEXTURE_2D, feedbackColor);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, feedbackWidth, feedbackHeight, 0,
                             GL_RGBA, GL_FLOAT, nullptr);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glBindRenderbuffer(GL_RENDERBUFFER, feedbackDepth);
                glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, feedbackWidth, feedbackHeight);
                glBindFramebuffer(GL_FRAMEBUFFER, feedbackFBO);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, feedbackColor, 0);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, feedbackDepth);
                require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                        "Shadow feedback framebuffer is incomplete");
            }
            glBindFramebuffer(GL_FRAMEBUFFER, feedbackFBO);
            glViewport(0, 0, feedbackWidth, feedbackHeight);
            glClearColor(0,0,0,0);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            feedbackShader.use();
            feedbackShader.setMat4("viewProjection", viewProjection);
            feedbackShader.setMat4("lightMatrix", lightMatrix);
            feedbackShader.setVec2("derivativeScale", static_cast<float>(feedbackWidth)/sceneWidth,
                                  static_cast<float>(feedbackHeight)/height);
            feedbackShader.setFloat("lodBias", lodBias);
            feedbackShader.setInt("mode", mode);
            renderScene(feedbackShader);
            // This readback waits for feedback rendering to finish. Keeping the
            // allocator on the CPU makes paging easy to inspect, at the cost of
            // a GPU/CPU stall; a production renderer can allocate on the GPU.
            glReadPixels(0, 0, feedbackWidth, feedbackHeight, GL_RGBA, GL_FLOAT, feedbackPixels.data());

            // 2. Accumulate requests from visible receivers and their ancestors.
            // -----------------------------------------------------------------
            for (auto &page : pages)
                page.demand = 0;
            for (const auto &pixel : feedbackPixels)
            {
                if (pixel.w < 0.5f || pixel.x < 0 || pixel.y < 0 || pixel.x >= 1 || pixel.y >= 1)
                    continue;
                const int desired = std::clamp(static_cast<int>(pixel.z), 0, Levels - 1);
                float weight = 1;
                for (int mip = desired; mip < Levels; ++mip, weight *= 0.25f)
                {
                    const int side = VirtualPages >> mip;
                    // floor(UV * grid size) selects the containing virtual page.
                    // Parents receive less weight so frequent fine pages win.
                    const int x = static_cast<int>(pixel.x * side);
                    const int y = static_cast<int>(pixel.y * side);
                    pages[mipOffsets[mip] + y*side + x].demand += weight;
                }
            }

            // 3. Choose the working set, then allocate or evict physical layers.
            // ----------------------------------------------------------------
            ++cacheFrame;
            rendered = pending = requested = 0;
            std::vector<int> pagesToRender;
            // The root is pinned to slot 0. Refresh it even while paused so a
            // cleared cache still has valid shadows. It bypasses the detail budget.
            if (pages[rootPage].slot < 0)
            {
                owners[0] = rootPage;
                pages[rootPage].slot = 0;
                pagesToRender.push_back(rootPage);
            }
            std::vector<int> wanted;
            for (int i = 0; i < static_cast<int>(pages.size()); ++i)
                if (i != rootPage && pages[i].demand > 0)
                    wanted.push_back(i);
            requested = static_cast<int>(wanted.size());
            std::sort(wanted.begin(), wanted.end(), [&](int a, int b) {
                if (pages[a].demand != pages[b].demand)
                    return pages[a].demand > pages[b].demand;
                return a < b; // Stable working set when scores tie.
            });
            // Protect the complete chosen set before allocating. Otherwise a
            // stationary overloaded view could repeatedly evict its own pages.
            wanted.resize(std::min(wanted.size(), static_cast<size_t>(Capacity - 1)));
            std::vector<bool> protectedPage(pages.size(), false);
            protectedPage[rootPage] = true;
            for (int id : wanted)
            {
                protectedPage[id] = true;
                if (pages[id].slot >= 0)
                    pages[id].lastUsed = cacheFrame;
            }
            int detailScheduled = 0;
            for (int id : wanted)
            {
                if (pages[id].slot >= 0)
                    continue;
                if (!streaming || detailScheduled >= budget)
                {
                    ++pending;
                    continue;
                }
                int slot = -1;
                // Prefer a free layer; otherwise choose the least recently used
                // layer outside this frame's working set. Never evict the root.
                for (int s = 1; s < Capacity; ++s)
                    if (owners[s] < 0 || (!protectedPage[owners[s]] &&
                        (slot < 0 || pages[owners[s]].lastUsed < pages[owners[slot]].lastUsed)))
                    {
                        slot = s;
                        if (owners[s] < 0) break;
                    }
                require(slot >= 0, "No unprotected shadow page available");
                if (owners[slot] >= 0)
                {
                    pages[owners[slot]].slot = -1;
                    ++evictions;
                }
                owners[slot] = id;
                pages[id].slot = slot;
                pages[id].lastUsed = cacheFrame;
                pagesToRender.push_back(id);
                ++detailScheduled;
            }

            // 4. Render newly admitted pages with a cropped light projection.
            // --------------------------------------------------------------
            depthShader.use();
            glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
            glViewport(0, 0, PageSize, PageSize);
            for (int id : pagesToRender)
            {
                const auto &page = pages[id];
                const float side = static_cast<float>(VirtualPages >> page.mip);
                // Each page spans 2/side in the full light's [-1,1] clip range.
                // Scale and shift its center to fill one physical layer. Leave
                // z and w unchanged so all pages store comparable light depths.
                glm::mat4 crop(1);
                crop[0][0] = crop[1][1] = side;
                crop[3][0] = side - 1 - 2*page.x;
                crop[3][1] = side - 1 - 2*page.y;
                glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowPages, 0, page.slot);
                glClear(GL_DEPTH_BUFFER_BIT);
                depthShader.setMat4("viewProjection", crop*lightMatrix);
                renderScene(depthShader); // Include off-camera shadow casters too.
                ++rendered;
            }

            // 5. Publish mappings only after every admitted page has been rendered.
            // -------------------------------------------------------------------
            // Zero means absent; layer + 1 keeps physical layer 0 distinguishable.
            pageTableEntries.fill(0);
            for (const auto &page : pages)
                pageTableEntries[(rowOffset(page.mip)+page.y)*VirtualPages+page.x] = page.slot+1;
            glBindTexture(GL_TEXTURE_2D, pageTable);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, VirtualPages, TableHeight, GL_RED_INTEGER, GL_INT,
                            pageTableEntries.data());
            const int residentCount = static_cast<int>(std::count_if(owners.begin(), owners.end(),
                [](int id) { return id >= 0; }));
            totalRendered += rendered;
            maxRequested = std::max(maxRequested, requested);

            // 6. Translate virtual addresses through the table in the lighting pass.
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, width, height);
            glClearColor(0.035f,0.045f,0.065f,1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glViewport(0, 0, sceneWidth, height);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D_ARRAY, shadowPages);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, pageTable);
            sceneShader.use();
            sceneShader.setMat4("viewProjection", viewProjection);
            sceneShader.setMat4("lightMatrix", lightMatrix);
            sceneShader.setVec3("lightDirection", lightDirection);
            sceneShader.setInt("mode", mode);
            sceneShader.setBool("residency", residency);
            sceneShader.setFloat("lodBias", lodBias);
            renderScene(sceneShader);

            // Debug views and the shared help overlay are drawn after lighting.
            glDisable(GL_DEPTH_TEST);
            if (panels)
            {
                debugShader.use();
                debugShader.setInt("debugMip", debugMip);
                glUniform1iv(glGetUniformLocation(debugShader.ID, "owners"), Capacity, owners.data());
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
            activity << modes[mode] << (streaming ? " | streaming" : " | paused") << " | resident " << residentCount
                     << "/64 | requested " << requested << " | pending " << pending << " | rendered "
                     << rendered << " (budget " << budget << ") | evictions " << evictions;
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
                require(residentCount <= Capacity, "Smoke: cache exceeded capacity");
                require(feedbackWidth <= 320 && feedbackHeight <= 320, "Smoke: unbounded feedback target");
                require(owners[0] == rootPage, "Smoke: root fallback lost");
                for (int s = 0; s < Capacity; ++s)
                    if (owners[s] >= 0)
                        require(pages[owners[s]].slot == s, "Smoke: stale page mapping");
                require(rendered <= budget+1, "Smoke: page budget exceeded");
                if (frame == 19) require(rendered == 0, "Smoke: static cache did not settle");
                if (frame == 50) require(residentCount == 1 && rendered == 1, "Smoke: invalidation while paused failed");
                if (frame == 54) require(residentCount == 1 && rendered == 0, "Smoke: paused cache changed");
                if (frame == 74) require(rendered == 0 && requested == 0, "Smoke: coarse mode requested detail");
                if (frame == 19 || frame == 54 || frame == 94) validateGpuCache(pageTable, shadowPages, pages);
                require(glGetError() == GL_NO_ERROR, "Smoke: OpenGL error");
            }
            if (now >= nextTitle)
            {
                glfwSetWindowTitle(window, ("Virtual / Adaptive Shadow Mapping | " + activity.str()).c_str());
                nextTitle = now+0.25;
            }
            if (smoke && frame == 94)
            {
                require(totalRendered > 64 && maxRequested > 64 && evictions > 0, "Smoke: paging pressure was not exercised");
                if (!capturePath.empty()) capture(capturePath, width, height);
                std::cout << "SMOKE PASS: " << totalRendered << " page renders, max " << maxRequested
                          << " requests, " << evictions << " evictions; stable reuse, budgets, pause, light invalidation and fallback verified.\n";
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            else if (!smoke && !capturePath.empty() && frame == 30)
                capture(capturePath, width, height);
            // Present this frame; input is polled at the start of the next one.
            glfwSwapBuffers(window);
            ++frame;
        }
        // Release resources before destroying their OpenGL context.
        // ---------------------------------------------------------
        text.release();
        glDeleteVertexArrays(1, &cubeVAO);
        glDeleteBuffers(1, &cubeVBO);
        glDeleteTextures(1, &shadowPages);
        glDeleteTextures(1, &pageTable);
        glDeleteFramebuffers(1, &shadowFBO);
        glDeleteTextures(1, &feedbackColor);
        glDeleteRenderbuffers(1, &feedbackDepth);
        glDeleteFramebuffers(1, &feedbackFBO);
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

// Reuse the same static scene for feedback, shadow pages, and final lighting.
void addBox(glm::vec3 center, glm::vec3 scale, glm::vec3 color)
{
    sceneObjects.push_back({glm::scale(glm::translate(glm::mat4(1), center), scale), color});
}

void renderScene(const Shader &shader)
{
    glBindVertexArray(cubeVAO);
    for (const auto &object : sceneObjects)
    {
        shader.setMat4("model", object.model);
        shader.setVec3("baseColor", object.color);
        glDrawArrays(GL_TRIANGLES, 0, 36);
    }
}

int rowOffset(int mip)
{
    // Stack the mip grids in the page-table texture: their first rows are
    // 0, 64, 96, 112, 120, 124, 126 (sum of all preceding grid heights).
    return 2 * VirtualPages - (2 * VirtualPages >> mip);
}

void require(bool condition, const char *message)
{
    if (!condition) throw std::runtime_error(message);
}

void validateGpuCache(GLuint pageTable, GLuint shadowPages, const std::vector<Page> &pages)
{
    std::array<int, VirtualPages * TableHeight> table{};
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, pageTable);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED_INTEGER, GL_INT, table.data());
    for (const auto &page : pages)
        require(table[(rowOffset(page.mip)+page.y)*VirtualPages+page.x] == page.slot+1,
                "Smoke: GPU page table differs from CPU ownership");
    std::vector<float> depth(PageSize * PageSize * Capacity);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, shadowPages);
    glGetTexImage(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
    const auto rootEnd = depth.begin() + PageSize*PageSize;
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
