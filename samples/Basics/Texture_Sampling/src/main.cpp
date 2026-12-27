/*
    Texture sampling, sampler objects and texture views

    Compare four lookups on the same brick wall. Change the filter with F,
    restrict the mip chain with V and press H for all controls.
*/

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "stb_image.h"
#include "modules/filesystem.h"
#include "modules/shader_m.h"
#include "modules/window.h"
#include "modules/sample_input.h"
#include "modules/help_overlay.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace
{
// settings
constexpr unsigned int SCR_WIDTH = 1200;
constexpr unsigned int SCR_HEIGHT = 800;

constexpr int ViewBase = 2;
constexpr int ViewLevels = 4;

struct Settings
{
    float lod = 3.5f;
    int gradientScale = 4;
    bool trilinear = true;
    bool useView = false;
};

// Input, callbacks and rendering helpers are defined after main().
void framebuffer_size_callback(GLFWwindow *window, int width, int height);
GLuint loadMipChain(int &levels);
void processInput(Settings &settings, int levels);
} // namespace

int main()
{
    try
    {
        // glfw: initialize and configure
        // ------------------------------
        if (!glfwInit())
            return -1;
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

        // glfw window creation
        // --------------------
        GLFWwindow *window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "Texture Sampling", nullptr, nullptr);
        if (!window)
        {
            std::cerr << "Texture sampling requires OpenGL 4.3 for texture views\n";
            glfwTerminate();
            return -1;
        }
        glfwMakeContextCurrent(window);
        glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);

        // glad: load all OpenGL function pointers
        // ---------------------------------------
        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
        {
            std::cerr << "Failed to initialize GLAD\n";
            glfwDestroyWindow(window);
            glfwTerminate();
            return -1;
        }
        glfwSwapInterval(1);
        int framebufferWidth = 0, framebufferHeight = 0;
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
        framebuffer_size_callback(window, framebufferWidth, framebufferHeight);
        icon(window);
        sample_help::initialize(window, {{"Esc", "Exit sample"},
                                         {"F", "Nearest / trilinear filtering"},
                                         {"V", "Full texture / view of levels 2 to 5"},
                                         {"Up / Down", "Change explicit LOD by half a level"},
                                         {"Left / Right", "Halve / double the UV gradients"},
                                         {"R", "Reset comparison"}});
        TextRenderer text;
        const bool textReady = text.Load(FileSystem::getPath("content/fonts/GO-Regular.ttf"), 20);

        // A view shares immutable storage. Its level zero addresses level two
        // of the original texture. Generate a name but leave it unbound.
        // glTextureView requires a name that has not yet been used.
        int levels = 0;
        GLuint texture = loadMipChain(levels);
        GLuint view;
        glGenTextures(1, &view);
        glTextureView(view, GL_TEXTURE_2D, texture, GL_RGBA8, ViewBase, ViewLevels, 0, 1);

        // Samplers override the filtering state on a texture unit. Both can
        // be used with either texture name without changing the image data.
        GLuint nearest, trilinear;
        glGenSamplers(1, &nearest);
        glSamplerParameteri(nearest, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
        glSamplerParameteri(nearest, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glGenSamplers(1, &trilinear);
        glSamplerParameteri(trilinear, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glSamplerParameteri(trilinear, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        // set up vertex data and configure vertex attributes
        // --------------------------------------------------
        const float vertices[] = {-1, -1, 0, 0, 1, -1, 1, 0, 1, 1, 1, 1, -1, 1, 0, 1};
        const unsigned int indices[] = {0, 1, 2, 0, 2, 3};
        GLuint vao, vbo, ebo;
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glGenBuffers(1, &vbo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
        glGenBuffers(1, &ebo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void *>(2 * sizeof(float)));
        glEnableVertexAttribArray(1);

        // build and compile our shader program
        // ------------------------------------
        Shader shader(FileSystem::getSamplePath("shader/sampling.vert").c_str(),
                      FileSystem::getSamplePath("shader/sampling.frag").c_str());
        GLint linked = GL_FALSE;
        glGetProgramiv(shader.ID, GL_LINK_STATUS, &linked);
        if (!linked)
            throw std::runtime_error("Texture sample shader could not be linked; check the sidecar files");
        shader.use();
        shader.setInt("wall", 0);
        Settings settings;

        // render loop
        // -----------
        while (!glfwWindowShouldClose(window))
        {
            // input
            // -----
            sample_input::poll(window);
            processInput(settings, levels);
            int width, height;
            glfwGetFramebufferSize(window, &width, &height);
            if (width <= 0 || height <= 0)
            {
                glfwWaitEventsTimeout(0.05);
                continue;
            }

            // render
            // ------
            glClearColor(0.025f, 0.03f, 0.045f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            const int panelWidth = std::max(1, width / 2 - 18);
            const int panelHeight = std::max(1, (height - 56) / 2 - 46);
            shader.use();
            shader.setFloat("lod", settings.lod);
            shader.setFloat("gradientScale", static_cast<float>(settings.gradientScale));
            shader.setFloat("aspect", static_cast<float>(panelWidth) / panelHeight);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, settings.useView ? view : texture);
            glBindSampler(0, settings.trilinear ? trilinear : nearest);
            glBindVertexArray(vao);
            for (int panel = 0; panel < 4; ++panel)
            {
                shader.setInt("method", panel);
                glViewport(12 + (panel % 2) * (width / 2), 12 + (1 - panel / 2) * (panelHeight + 46),
                           panelWidth, panelHeight);
                glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
            }
            // The font atlas uses its own filtering state on unit zero.
            glBindSampler(0, 0);
            glViewport(0, 0, width, height);
            if (textReady)
            {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                text.setWindowSize(width, height);
                const float scale = std::min(0.8f, width / 1500.0f);
                auto label = [&](const std::string &line, float x, float y)
                { text.RenderText(line, x, y, scale, {0.9f, 0.94f, 1.0f}); };
                const int level = static_cast<int>(settings.lod);
                const std::string lod = std::to_string(level) + (settings.lod > level ? ".5" : ".0");
                const std::string filter = settings.trilinear ? "Trilinear" : "Nearest";
                const std::string range = settings.useView ? "View 0-3 = source 2-5" :
                                                            "Full chain 0-" + std::to_string(levels - 1);
                label("F  " + filter + "     V  " + range + "     Up/Down  LOD     Left/Right  Gradients     R  Reset",
                      116, 20);
                const float right = width / 2 + 12.0f;
                const float bottom = static_cast<float>(height - panelHeight - 40);
                label("texture  |  implicit LOD", 12, 62);
                label("textureLod  |  explicit LOD " + lod, right, 62);
                label("textureGrad  |  UV gradients x" + std::to_string(settings.gradientScale), 12, bottom);
                label("texelFetch  |  level " + std::to_string(level) + ", unfiltered", right, bottom);
                glDisable(GL_BLEND);
            }
            sample_help::render();
            glfwSwapBuffers(window);
        }
        text.release();
        sample_help::shutdown();
        glDeleteSamplers(1, &nearest);
        glDeleteSamplers(1, &trilinear);
        glDeleteTextures(1, &view);
        glDeleteTextures(1, &texture);
        // release geometry resources
        // --------------------------
        glDeleteVertexArrays(1, &vao);
        glDeleteBuffers(1, &vbo);
        glDeleteBuffers(1, &ebo);
        glDeleteProgram(shader.ID);
        glfwDestroyWindow(window);
        glfwTerminate();
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Texture sample: " << error.what() << '\n';
        sample_help::shutdown();
        glfwTerminate();
        return -1;
    }
}

namespace
{
// glfw: update the viewport when the framebuffer size changes
void framebuffer_size_callback(GLFWwindow *, int width, int height)
{
    glViewport(0, 0, width, height);
}

GLuint loadMipChain(int &levels)
{
    int width, height, channels;
    stbi_set_flip_vertically_on_load(true);
    const std::string path = FileSystem::getPath("content/images/brickwall.jpg");
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        stbi_load(path.c_str(), &width, &height, &channels, STBI_rgb_alpha), stbi_image_free);
    if (!pixels)
        throw std::runtime_error("Could not load " + path);

    // Count the base image and every halving down to the final 1 x 1 texel.
    levels = 1;
    for (int size = std::max(width, height); size > 1; size /= 2)
        ++levels;
    if (levels < ViewBase + ViewLevels)
        throw std::runtime_error("Image too small for the selected mip range");

    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexStorage2D(GL_TEXTURE_2D, levels, GL_RGBA8, width, height);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.get());
    glGenerateMipmap(GL_TEXTURE_2D);
    return texture;
}

void processInput(Settings &settings, int levels)
{
    if (sample_input::pressed[GLFW_KEY_F])
        settings.trilinear = !settings.trilinear;
    if (sample_input::pressed[GLFW_KEY_V])
        settings.useView = !settings.useView;
    if (sample_input::pressed[GLFW_KEY_UP])
        settings.lod += 0.5f;
    if (sample_input::pressed[GLFW_KEY_DOWN])
        settings.lod -= 0.5f;
    // Keep the integer level valid for texelFetch when switching to the view.
    const int count = settings.useView ? ViewLevels : levels;
    settings.lod = std::clamp(settings.lod, 0.0f, static_cast<float>(count - 1));
    if (sample_input::pressed[GLFW_KEY_LEFT])
        settings.gradientScale = std::max(1, settings.gradientScale / 2);
    if (sample_input::pressed[GLFW_KEY_RIGHT])
        settings.gradientScale = std::min(32, settings.gradientScale * 2);
    if (sample_input::pressed[GLFW_KEY_R])
        settings = Settings{};
}
} // namespace
