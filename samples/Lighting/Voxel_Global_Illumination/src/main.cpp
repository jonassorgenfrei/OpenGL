/*
    Voxel-based global illumination / diffuse voxel cone tracing.
    Box voxelization -> shadowed radiance injection -> filtered volume mips ->
    five-cone diffuse gather. The rendering steps remain directly in main().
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
constexpr glm::vec3 VolumeMin(-5, -1, -5);
constexpr float VolumeSize = 10;
constexpr int MaxBoxes = 16; // Also the uniform-array size in voxelize.comp.
struct Box { glm::vec3 center, size, color; float emission = 0; };
Camera camera({0, 3.2f, 11}, {0, 1, 0}, -90, -12);
double lastMouseX = 0, lastMouseY = 0;
bool dragging = false;
GLuint cubeVAO = 0, cubeVBO = 0;

void mouseCallback(GLFWwindow *window, double x, double y);
void scrollCallback(GLFWwindow *, double, double y);
void renderScene(const Shader &shader, const std::vector<Box> &boxes, bool neutral);
void require(bool condition, const char *message);
double validateVolume(GLuint material, GLuint radiance, int resolution);
std::vector<float> readFrame(int width, int height);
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
        else { std::cerr << "Usage: Voxel_Global_Illumination [--smoke-test] [--capture image.ppm]\n"; return 1; }
    }
    GLFWwindow *window = nullptr;
    try
    {
        // Initialize the shared window, camera controls, and help overlay.
        // --------------------------------------------------------------
        require(glfwInit() == GLFW_TRUE, "Could not initialize GLFW");
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        if (smoke) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        window = glfwCreateWindow(smoke ? 960 : 1280, smoke ? 640 : 800,
                                  "Voxel Global Illumination", nullptr, nullptr);
        require(window != nullptr, "OpenGL 4.3 is required (compute shaders and image load/store)");
        glfwMakeContextCurrent(window);
        require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0,
                "Could not load OpenGL functions");
        require(GLAD_GL_VERSION_4_3 != 0, "The driver does not provide OpenGL 4.3");
        glfwSwapInterval(smoke ? 0 : 1);
        glfwSetFramebufferSizeCallback(window, sample_window::framebuffer_size_callback);
        glfwSetCursorPosCallback(window, mouseCallback);
        glfwSetScrollCallback(window, scrollCallback);
        icon(window);
        std::cout << "OpenGL: " << glGetString(GL_VERSION) << " | " << glGetString(GL_RENDERER) << '\n';
        sample_help::initialize(window, {{"Esc", "Exit sample"}, {"WASD / Q E", "Move / down and up"},
            {"Hold RMB / wheel", "Look / zoom"}, {"R", "Reset camera"},
            {"T", "GI + direct / direct / indirect / occlusion"},
            {"V", "Scene / voxel albedo / voxel radiance"}, {"F", "Show / hide horizontal slice"},
            {"N", "Cycle slice mip"}, {"[ / ]", "Lower / raise slice"},
            {"G", "Grid resolution: 64 / 128"}, {"L", "Change light direction"},
            {"C", "Colored / neutral walls"}, {"Space", "Animate box and rebuild voxels"},
            {"- / +", "Decrease / increase indirect gain"}});

        // Compile sample-local shaders; use the shared Shader and path modules.
        // -------------------------------------------------------------------
        Shader voxelize(FileSystem::getSamplePath("shader/voxelize.comp").c_str());
        Shader inject(FileSystem::getSamplePath("shader/inject.comp").c_str());
        Shader scene(FileSystem::getSamplePath("shader/scene.vert").c_str(),
                     FileSystem::getSamplePath("shader/scene.frag").c_str());
        Shader debug(FileSystem::getSamplePath("shader/debug.vert").c_str(),
                     FileSystem::getSamplePath("shader/debug.frag").c_str());
        for (GLuint program : {voxelize.ID, inject.ID, scene.ID, debug.ID})
        {
            GLint linked = GL_FALSE;
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            require(linked == GL_TRUE, "Could not link sample shader");
        }
        inject.use(); inject.setInt("materials", 0); inject.setInt("normals", 1);
        for (auto *shader : {&scene, &debug})
        {
            shader->use(); shader->setInt("materials", 0); shader->setInt("radiance", 2);
        }
        for (auto *shader : {&voxelize, &scene, &debug})
        {
            shader->use(); shader->setVec3("volumeMin", VolumeMin); shader->setFloat("volumeSize", VolumeSize);
        }

        // Procedural cube geometry and a small open room, with no external assets.
        // Each Box record drives both drawing and analytic GPU voxelization.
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
        std::vector<Box> boxes = {
            {{0,-0.2f,0}, {8.4f,0.4f,8.4f}, {0.72f,0.72f,0.72f}},
            {{0,2.4f,-4.1f}, {8.4f,4.8f,0.3f}, {0.72f,0.72f,0.72f}},
            {{-4.1f,2.4f,0}, {0.3f,4.8f,8.4f}, {0.85f,0.08f,0.04f}},
            {{4.1f,2.4f,0}, {0.3f,4.8f,8.4f}, {0.04f,0.16f,0.85f}},
            {{-1.35f,1,-1}, {1.6f,2,1.6f}, {0.75f,0.75f,0.75f}},
            {{1.4f,0.65f,1}, {1.4f,1.3f,1.4f}, {0.75f,0.75f,0.75f}},
            {{0,3.8f,-3.85f}, {2,0.25f,0.3f}, {1,0.6f,0.2f}, 5.0f}
        };
        require(boxes.size() <= MaxBoxes, "Too many boxes for voxelization uniform arrays");

        // Dense material, normal/emission, and radiance/opacity volumes. The
        // loop allocates them initially and reallocates after a resolution change.
        GLuint volumes[3]{}; // units 0 = albedo/occupancy, 1 = normal/emission, 2 = radiance/opacity
        glGenTextures(3, volumes);
        GLuint emptyVAO = 0;
        glGenVertexArrays(1, &emptyVAO);
        TextRenderer text;
        const bool textReady = text.Load(FileSystem::getPath("content/fonts/GO-Regular.ttf"), 18);
        bool dirty = true, neutral = false, alternateLight = false, animate = false, panel = true;
        int resolution = 64, allocatedResolution = 0, mip = 0, mode = 0, view = 0;
        float slice = 0.2f, giStrength = 1.0f, animationTime = 0;
        unsigned int rebuilds = 0;
        int frame = 0;
        double previous = glfwGetTime(), nextTitle = 0, neutralEnergy = 0;
        std::vector<float> fullFrame, coloredIndirect;
        const char *modes[] = {"direct + voxel GI", "direct only", "indirect only", "cone visibility"};
        const char *views[] = {"scene", "voxel albedo", "voxel radiance"};
        glEnable(GL_DEPTH_TEST);

        while (!glfwWindowShouldClose(window))
        {
            sample_input::poll(window);
            const double now = glfwGetTime();
            const float dt = static_cast<float>(std::min(now - previous, 0.05));
            previous = now;
            if (sample_input::down[GLFW_KEY_W]) camera.ProcessKeyboard(FORWARD, dt);
            if (sample_input::down[GLFW_KEY_S]) camera.ProcessKeyboard(BACKWARD, dt);
            if (sample_input::down[GLFW_KEY_A]) camera.ProcessKeyboard(LEFT, dt);
            if (sample_input::down[GLFW_KEY_D]) camera.ProcessKeyboard(RIGHT, dt);
            if (sample_input::down[GLFW_KEY_Q]) camera.ProcessKeyboard(DOWN, dt);
            if (sample_input::down[GLFW_KEY_E]) camera.ProcessKeyboard(UP, dt);
            if (sample_input::pressed[GLFW_KEY_R]) camera = Camera({0,3.2f,11}, {0,1,0}, -90, -12);
            if (sample_input::pressed[GLFW_KEY_T]) mode = (mode + 1) % 4;
            if (sample_input::pressed[GLFW_KEY_V]) view = (view + 1) % 3;
            if (sample_input::pressed[GLFW_KEY_F]) panel = !panel;
            if (sample_input::pressed[GLFW_KEY_N]) mip = (mip + 1) % (resolution == 64 ? 7 : 8);
            if (sample_input::down[GLFW_KEY_LEFT_BRACKET]) slice = std::max(0.0f, slice - dt * 0.25f);
            if (sample_input::down[GLFW_KEY_RIGHT_BRACKET]) slice = std::min(1.0f, slice + dt * 0.25f);
            if (sample_input::down[GLFW_KEY_MINUS]) giStrength = std::max(0.0f, giStrength - dt);
            if (sample_input::down[GLFW_KEY_EQUAL]) giStrength = std::min(4.0f, giStrength + dt);
            if (sample_input::pressed[GLFW_KEY_G]) { resolution = resolution == 64 ? 128 : 64; dirty = true; mip = 0; }
            if (sample_input::pressed[GLFW_KEY_L]) { alternateLight = !alternateLight; dirty = true; }
            if (sample_input::pressed[GLFW_KEY_C]) { neutral = !neutral; dirty = true; }
            if (sample_input::pressed[GLFW_KEY_SPACE]) animate = !animate;
            if (animate)
            {
                animationTime += dt;
                boxes[5].center.x = 1.4f + 1.1f * std::sin(animationTime);
                dirty = true;
            }

            // Deterministic GPU test: comparisons first, then all display modes,
            // material/light changes, moved geometry, reallocation, and resize.
            if (smoke)
            {
                panel = false;
                if (frame == 1) mode = 1;
                if (frame == 2) mode = 2;
                if (frame == 3) mode = 3;
                if (frame == 4) view = 1;
                if (frame == 5) view = 2;
                if (frame == 6) { view = 0; mode = 2; neutral = true; dirty = true; }
                if (frame == 7) { mode = 0; alternateLight = true; dirty = true; }
                if (frame == 8) { boxes[5].center.x = -1.6f; dirty = true; }
                if (frame == 9) { resolution = 128; dirty = true; }
                if (frame == 10) { panel = true; mip = 3; slice = 0.2f; }
                if (frame == 11) glfwSetWindowSize(window, 640, 480);
                if (frame == 12)
                {
                    resolution = 64; mip = 0; neutral = false; alternateLight = false;
                    boxes[5].center.x = 1.4f; dirty = true;
                }
            }
            int width = 0, height = 0;
            glfwGetFramebufferSize(window, &width, &height);
            if (width <= 0 || height <= 0) { glfwWaitEventsTimeout(0.05); continue; }
            const int levels = resolution == 64 ? 7 : 8;
            const glm::vec3 lightDirection = glm::normalize(alternateLight ? glm::vec3(-0.65f,1,0.2f) : glm::vec3(0.65f,1,0.2f));
            const glm::vec3 lightColor(4.0f, 3.8f, 3.5f);

            // 1. Allocate every mip explicitly. Mutable storage allows the G key
            // to switch dimensions without recreating the texture names.
            if (allocatedResolution != resolution)
            {
                for (int texture = 0; texture < 3; ++texture)
                {
                    glActiveTexture(GL_TEXTURE0 + texture);
                    glBindTexture(GL_TEXTURE_3D, volumes[texture]);
                    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, texture == 2 ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, texture == 2 ? GL_LINEAR : GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
                    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
                    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_BORDER);
                    const GLfloat border[] = {0,0,0,0};
                    glTexParameterfv(GL_TEXTURE_3D, GL_TEXTURE_BORDER_COLOR, border);
                    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAX_LEVEL, texture == 2 ? levels - 1 : 0);
                    for (int level = 0; level < (texture == 2 ? levels : 1); ++level)
                    {
                        const int side = resolution >> level;
                        glTexImage3D(GL_TEXTURE_3D, level, texture == 0 ? GL_RGBA8 : GL_RGBA16F,
                                     side, side, side, 0, GL_RGBA, GL_FLOAT, nullptr);
                    }
                }
                allocatedResolution = resolution;
            }
            for (int texture = 0; texture < 3; ++texture)
            {
                glActiveTexture(GL_TEXTURE0 + texture);
                glBindTexture(GL_TEXTURE_3D, volumes[texture]);
            }
            // Reuse the volume while only the camera or display settings change.
            // Geometry, material, light, and grid changes rebuild the entire grid.
            if (dirty)
            {
                // A later image overwrite must wait for earlier frames' sampler
                // reads too; this matters when continuously animating geometry.
                glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
                // 2. Analytically voxelize solid axis-aligned boxes on the GPU.
                // Unlike triangle rasterization, each voxel has one writer.
                voxelize.use();
                voxelize.setInt("resolution", resolution);
                voxelize.setInt("boxCount", static_cast<int>(boxes.size()));
                for (size_t i = 0; i < boxes.size(); ++i)
                {
                    const auto &box = boxes[i];
                    const std::string index = "[" + std::to_string(i) + "]";
                    voxelize.setVec3("boxMin" + index, box.center - box.size * 0.5f);
                    voxelize.setVec3("boxMax" + index, box.center + box.size * 0.5f);
                    voxelize.setVec3("boxColor" + index, neutral && (i == 2 || i == 3) ? glm::vec3(0.72f) : box.color);
                    voxelize.setFloat("boxEmission" + index, box.emission);
                }
                glBindImageTexture(0, volumes[0], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA8);
                glBindImageTexture(1, volumes[1], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
                glDispatchCompute(resolution / 4, resolution / 4, resolution / 4);
                // Image stores must be visible to the injection sampler reads.
                glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT);

                // 3. Inject shadowed directional light and emission. Occupancy
                // rays provide direct visibility; no shadow-map assets are needed.
                inject.use();
                inject.setInt("resolution", resolution);
                inject.setVec3("lightDirection", lightDirection);
                inject.setVec3("lightColor", lightColor);
                glBindImageTexture(0, volumes[2], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
                glDispatchCompute(resolution / 4, resolution / 4, resolution / 4);
                // Mipmap generation is a texture update reading compute output.
                glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

                // 4. Filter premultiplied outgoing radiance and opacity together.
                // Coarser mip levels approximate increasingly wide cone footprints.
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_3D, volumes[2]);
                glGenerateMipmap(GL_TEXTURE_3D);
                dirty = false;
                ++rebuilds;
            }

            // 5. Rasterize the scene and gather one indirect diffuse bounce with
            // five cones. Direct-only and visibility modes aid comparison.
            glViewport(0, 0, width, height);
            glClearColor(0.035f, 0.045f, 0.065f, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            const glm::mat4 viewProjection = glm::perspective(glm::radians(camera.Zoom),
                static_cast<float>(width) / height, 0.1f, 100.0f) * camera.GetViewMatrix();
            if (view == 0)
            {
                scene.use();
                scene.setMat4("viewProjection", viewProjection);
                scene.setInt("resolution", resolution);
                scene.setInt("mode", mode);
                scene.setFloat("giStrength", giStrength);
                scene.setVec3("lightDirection", lightDirection);
                scene.setVec3("lightColor", lightColor);
                renderScene(scene, boxes, neutral);
            }
            glDisable(GL_DEPTH_TEST);
            debug.use();
            debug.setMat4("inverseViewProjection", glm::inverse(viewProjection));
            debug.setVec3("cameraPosition", camera.Position);
            debug.setInt("resolution", resolution);
            debug.setInt("mip", mip);
            debug.setFloat("slice", slice);
            glBindVertexArray(emptyVAO);
            if (view != 0)
            {
                debug.setInt("debugMode", view - 1);
                glDrawArrays(GL_TRIANGLES, 0, 3);
            }

            // Verify rendered lighting before any labels or panels cover it.
            if (smoke)
            {
                if (frame == 0) fullFrame = readFrame(width, height);
                if (frame == 1)
                {
                    const auto direct = readFrame(width, height);
                    int brighter = 0;
                    for (size_t i = 0; i < direct.size(); ++i)
                        if (fullFrame[i] > direct[i] + 0.01f) ++brighter;
                    require(brighter > 1000, "Smoke: indirect light did not brighten the image");
                    require(rebuilds == 1, "Smoke: display change rebuilt a static volume");
                }
                if (frame == 2)
                {
                    coloredIndirect = readFrame(width, height);
                    int lit = 0;
                    for (size_t i = 0; i < coloredIndirect.size(); i += 3)
                        if (std::max({coloredIndirect[i], coloredIndirect[i+1], coloredIndirect[i+2]}) > 0.15f) ++lit;
                    require(lit > 1000, "Smoke: indirect-only view is empty");
                }
                if (frame == 6)
                {
                    const auto neutralIndirect = readFrame(width, height);
                    int redder = 0;
                    // Probe white floor points, not the wall whose base color
                    // changed. Red-minus-green must fall with a neutral wall.
                    for (int z = 0; z < 4; ++z)
                        for (int x = 0; x < 3; ++x)
                        {
                            const glm::vec4 clip = viewProjection * glm::vec4(-3.5f+x*0.25f, 0, z*0.6f, 1);
                            const glm::vec2 uv = glm::vec2(clip) / clip.w * 0.5f + 0.5f;
                            const int px = static_cast<int>(uv.x*width), py = static_cast<int>(uv.y*height);
                            require(px >= 0 && px < width && py >= 0 && py < height, "Smoke: floor probe outside view");
                            const size_t index = (static_cast<size_t>(py)*width+px)*3;
                            const float coloredRG = coloredIndirect[index] - coloredIndirect[index+1];
                            const float neutralRG = neutralIndirect[index] - neutralIndirect[index+1];
                            if (coloredRG > neutralRG + 0.025f) ++redder;
                        }
                    require(redder >= 4, "Smoke: wall color did not produce color bleeding on the white floor");
                }
                if (frame == 0 || frame == 6 || frame == 7 || frame == 9 || frame == 12)
                {
                    const double energy = validateVolume(volumes[0], volumes[2], resolution);
                    if (frame == 6) neutralEnergy = energy;
                    if (frame == 7) require(std::abs(energy - neutralEnergy) > 1.0, "Smoke: light change left stale radiance");
                }
                if (frame == 8)
                {
                    // The center of the old moving box must become empty.
                    std::vector<unsigned char> data(static_cast<size_t>(resolution)*resolution*resolution*4);
                    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_3D, volumes[0]);
                    glGetTexImage(GL_TEXTURE_3D, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
                    const glm::ivec3 cell = glm::ivec3((glm::vec3(1.4f,0.65f,1) - VolumeMin) / VolumeSize * static_cast<float>(resolution));
                    require(data[((cell.z*resolution+cell.y)*resolution+cell.x)*4+3] == 0, "Smoke: moved box left stale voxels");
                }
            }

            // 6. Inspect the radiance mip chain using a horizontal XZ slice.
            int panelSide = std::max(1, std::min(width / 3, height / 3));
            if (panel)
            {
                debug.use(); debug.setInt("debugMode", 2);
                glViewport(width-panelSide-12, 12, panelSide, panelSide);
                glDrawArrays(GL_TRIANGLES, 0, 3);
            }
            glViewport(0, 0, width, height);
            std::ostringstream activity;
            activity << modes[mode] << " | " << views[view] << " | " << resolution << "^3 | gain "
                     << giStrength << " | rebuilds " << rebuilds << (animate ? " (moving)" : " (cached)");
            if (textReady)
            {
                text.setWindowSize(width, height);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                text.RenderBox(0, 0, static_cast<float>(width), 34, {0.025f,0.03f,0.05f,0.9f});
                text.RenderText(activity.str(), 12, 12, std::min(0.8f, width/1300.0f), {0.94f,0.96f,1});
                text.RenderBox(0, height-60.0f, static_cast<float>(width-panelSide-24), 60, {0.025f,0.03f,0.05f,0.9f});
                text.RenderText("T: compare lighting | C: wall colors | Space: move box | H: controls", 12, height-48.0f,
                                std::min(0.75f, width/1500.0f), {0.94f,0.96f,1});
                text.RenderText("Single diffuse bounce | dense box voxels | no constant ambient", 12, height-25.0f,
                                std::min(0.75f, width/1500.0f), {0.94f,0.96f,1});
                if (panel)
                {
                    const float x = static_cast<float>(width-panelSide-12), y = static_cast<float>(height-panelSide-40);
                    text.RenderBox(x, y, static_cast<float>(panelSide), 28, {0.025f,0.03f,0.05f,0.9f});
                    text.RenderText("XZ radiance | mip " + std::to_string(mip), x+5, y+7, 0.65f, {0.94f,0.96f,1});
                }
                glDisable(GL_BLEND);
            }
            sample_help::render(42);
            glEnable(GL_DEPTH_TEST);
            if (now >= nextTitle)
            {
                glfwSetWindowTitle(window, ("Voxel Global Illumination | " + activity.str()).c_str());
                nextTitle = now + 0.25;
            }
            if (smoke) require(glGetError() == GL_NO_ERROR, "Smoke: OpenGL error");
            if (smoke && frame == 13)
            {
                require(rebuilds == 6, "Smoke: unexpected rebuild count");
                require(width == 640 && height == 480, "Smoke: resize was not exercised");
                if (!capturePath.empty()) capture(capturePath, width, height);
                std::cout << "SMOKE PASS: volume occupancy, finite radiance, mip filtering, indirect lighting, color bleeding, static reuse, "
                             "light/material changes, moving geometry, 64/128 grids, debug views and resize verified.\n";
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            else if (!smoke && frame == 30 && !capturePath.empty()) capture(capturePath, width, height);
            glfwSwapBuffers(window);
            ++frame;
        }

        // Release resources while their context is still current.
        text.release();
        glDeleteTextures(3, volumes);
        glDeleteBuffers(1, &cubeVBO);
        glDeleteVertexArrays(1, &cubeVAO);
        glDeleteVertexArrays(1, &emptyVAO);
        for (GLuint program : {voxelize.ID, inject.ID, scene.ID, debug.ID}) glDeleteProgram(program);
        sample_help::shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Voxel GI: " << error.what() << '\n';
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
    lastMouseX = x; lastMouseY = y;
}
void scrollCallback(GLFWwindow *, double, double y) { camera.ProcessMouseScroll(static_cast<float>(y)); }

void renderScene(const Shader &shader, const std::vector<Box> &boxes, bool neutral)
{
    glBindVertexArray(cubeVAO);
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        const auto &box = boxes[i];
        shader.setMat4("model", glm::scale(glm::translate(glm::mat4(1), box.center), box.size));
        shader.setVec3("baseColor", neutral && (i == 2 || i == 3) ? glm::vec3(0.72f) : box.color);
        shader.setFloat("emission", box.emission);
        glDrawArrays(GL_TRIANGLES, 0, 36);
    }
}

void require(bool condition, const char *message) { if (!condition) throw std::runtime_error(message); }

double validateVolume(GLuint material, GLuint radiance, int resolution)
{
    const size_t count = static_cast<size_t>(resolution)*resolution*resolution;
    std::vector<unsigned char> occupancy(count*4);
    std::vector<float> light(count*4);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_3D, material);
    glGetTexImage(GL_TEXTURE_3D, 0, GL_RGBA, GL_UNSIGNED_BYTE, occupancy.data());
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_3D, radiance);
    glGetTexImage(GL_TEXTURE_3D, 0, GL_RGBA, GL_FLOAT, light.data());
    size_t occupied = 0, lit = 0;
    std::array<double,4> sums{};
    for (size_t i = 0; i < count; ++i)
    {
        const bool solid = occupancy[i*4+3] != 0;
        occupied += solid;
        require(light[i*4+3] == (solid ? 1.0f : 0.0f), "Smoke: opacity does not match occupancy");
        if (solid && light[i*4] + light[i*4+1] + light[i*4+2] > 0.01f) ++lit;
        for (int c = 0; c < 4; ++c)
        {
            const float value = light[i*4+c];
            require(std::isfinite(value) && value >= 0, "Smoke: invalid voxel radiance");
            if (!solid) require(value == 0, "Smoke: empty voxel contains light");
            sums[c] += value;
        }
    }
    require(occupied > count/100 && occupied < count/2, "Smoke: voxelization is empty or fills the volume");
    require(lit > 100, "Smoke: radiance injection is empty");
    // The final 1^3 mip should preserve the mean of the base level, including
    // empty cells. Allow for RGBA16F rounding at each reduction level.
    std::array<float,4> root{};
    glGetTexImage(GL_TEXTURE_3D, resolution == 64 ? 6 : 7, GL_RGBA, GL_FLOAT, root.data());
    for (int c = 0; c < 4; ++c)
        require(std::isfinite(root[c]) && std::abs(root[c] - sums[c]/count) < 0.002,
                "Smoke: radiance mip chain does not preserve average coverage/light");
    return sums[0] + sums[1] + sums[2];
}

std::vector<float> readFrame(int width, int height)
{
    std::vector<float> pixels(static_cast<size_t>(width)*height*3);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, width, height, GL_RGB, GL_FLOAT, pixels.data());
    return pixels;
}

void capture(const std::string &path, int width, int height)
{
    std::vector<unsigned char> pixels(static_cast<size_t>(width)*height*3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    std::ofstream out(path, std::ios::binary);
    require(static_cast<bool>(out), "Could not open capture file");
    out << "P6\n" << width << ' ' << height << "\n255\n";
    for (int y = height-1; y >= 0; --y)
        out.write(reinterpret_cast<const char *>(pixels.data() + static_cast<size_t>(y)*width*3), width*3);
    require(static_cast<bool>(out), "Could not write capture file");
}
} // namespace
