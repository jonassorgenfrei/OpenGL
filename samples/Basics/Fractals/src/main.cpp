/*
    Mandelbrot and Julia sets

    Both views iterate the same quadratic function in the complex plane.
    Use 1 and 2 to compare the roles of the pixel coordinates, WASD to pan,
    Up/Down to zoom and Left/Right to change the iteration limit.
*/

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include "modules/filesystem.h"
#include "modules/help_overlay.h"
#include "modules/sample_input.h"
#include "modules/shader_m.h"
#include "modules/window.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

void processInput(float deltaTime);
void framebufferSizeCallback(GLFWwindow*, int width, int height);
void resetView();

constexpr unsigned int SCR_WIDTH = 1000;
constexpr unsigned int SCR_HEIGHT = 700;

bool gJulia = false;
float gCenterX = -0.5f;
float gCenterY = 0.0f;
float gZoom = 1.0f;
int gIterations = 128;

int main()
{
    GLFWwindow *window = nullptr;
    GLuint vertexArray = 0;
    GLuint shaderProgram = 0;

    try
    {
        if (!glfwInit())
            throw std::runtime_error("Failed to initialize GLFW");

        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

        window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "Fractals", nullptr, nullptr);
        if (!window)
            throw std::runtime_error("Failed to create GLFW window");
        glfwMakeContextCurrent(window);
        glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);

        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
            throw std::runtime_error("Failed to initialize GLAD");

        glfwSwapInterval(1);
        icon(window);
        sample_help::initialize(window,
                                {{"1", "Mandelbrot set"},
                                 {"2", "Julia set"},
                                 {"W / A / S / D", "Pan"},
                                 {"Up / Down", "Zoom in / out"},
                                 {"Left / Right", "Change iteration limit"},
                                 {"R", "Reset view"},
                                 {"Esc", "Exit sample"}});

        Shader shader(FileSystem::getSamplePath("shader/fractals.vert").c_str(),
                      FileSystem::getSamplePath("shader/fractals.frag").c_str());
        shaderProgram = shader.ID;
        GLint linked = GL_FALSE;
        glGetProgramiv(shaderProgram, GL_LINK_STATUS, &linked);
        if (!linked)
            throw std::runtime_error("Fractal shaders could not be linked; check the sidecar files");

        // The vertex shader builds a full-screen triangle from gl_VertexID.
        glGenVertexArrays(1, &vertexArray);

        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(window, &width, &height);
        framebufferSizeCallback(window, width, height);

        double previousTime = glfwGetTime();
        double nextTitleUpdate = 0.0;
        while (!glfwWindowShouldClose(window))
        {
            sample_input::poll(window);
            const double currentTime = glfwGetTime();
            const float deltaTime = static_cast<float>(std::min(0.1, currentTime - previousTime));
            previousTime = currentTime;
            processInput(deltaTime);

            glfwGetFramebufferSize(window, &width, &height);
            if (width <= 0 || height <= 0)
            {
                glfwWaitEventsTimeout(0.05);
                continue;
            }

            glClearColor(0.04f, 0.05f, 0.07f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            shader.use();
            shader.setBool("julia", gJulia);
            shader.setVec2("center", gCenterX, gCenterY);
            shader.setFloat("zoom", gZoom);
            shader.setInt("maxIterations", gIterations);
            shader.setVec2("resolution", static_cast<float>(width), static_cast<float>(height));
            glBindVertexArray(vertexArray);
            glDrawArrays(GL_TRIANGLES, 0, 3);

            if (currentTime >= nextTitleUpdate)
            {
                std::ostringstream title;
                title << "Fractals | " << (gJulia ? "Julia" : "Mandelbrot") << " | zoom "
                      << std::fixed << std::setprecision(2) << gZoom << " | iterations " << gIterations;
                glfwSetWindowTitle(window, title.str().c_str());
                nextTitleUpdate = currentTime + 0.2;
            }

            sample_help::render();
            glfwSwapBuffers(window);
        }

        glDeleteVertexArrays(1, &vertexArray);
        glDeleteProgram(shaderProgram);
        sample_help::shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Fractals sample: " << error.what() << '\n';
        if (window)
        {
            if (vertexArray)
                glDeleteVertexArrays(1, &vertexArray);
            if (shaderProgram)
                glDeleteProgram(shaderProgram);
            sample_help::shutdown();
            glfwDestroyWindow(window);
        }
        glfwTerminate();
        return -1;
    }
}

void resetView()
{
    gCenterX = gJulia ? 0.0f : -0.5f;
    gCenterY = 0.0f;
    gZoom = 1.0f;
    gIterations = 128;
}

void framebufferSizeCallback(GLFWwindow*, int width, int height)
{
    glViewport(0, 0, width, height);
}

void processInput(float deltaTime)
{
    if (sample_input::pressed[GLFW_KEY_1] || sample_input::pressed[GLFW_KEY_2])
    {
        gJulia = sample_input::pressed[GLFW_KEY_2];
        resetView();
    }

    // Scale movement with the visible region so panning stays usable at high zoom.
    float step = 1.5f * deltaTime / gZoom;
    if (sample_input::down[GLFW_KEY_A])
        gCenterX -= step;
    if (sample_input::down[GLFW_KEY_D])
        gCenterX += step;
    if (sample_input::down[GLFW_KEY_W])
        gCenterY += step;
    if (sample_input::down[GLFW_KEY_S])
        gCenterY -= step;

    if (sample_input::pressed[GLFW_KEY_RIGHT])
        gIterations += 16;
    if (sample_input::pressed[GLFW_KEY_LEFT])
        gIterations -= 16;
    gIterations = std::clamp(gIterations, 16, 1024);

    if (sample_input::down[GLFW_KEY_UP])
        gZoom *= std::exp2(deltaTime);
    if (sample_input::down[GLFW_KEY_DOWN])
        gZoom /= std::exp2(deltaTime);
    gZoom = std::clamp(gZoom, 0.25f, 4096.0f);

    if (sample_input::pressed[GLFW_KEY_R])
        resetView();
}
