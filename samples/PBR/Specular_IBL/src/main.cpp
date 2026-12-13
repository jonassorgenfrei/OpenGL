/* 
 *	Specular IBL
 *		using the Epic Games' split sum approximation
 */

#include <glad/glad.h>
#include <cmath>
#include <GLFW/glfw3.h>
#include <stb_image.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "modules/shader_m.h"
#include "modules/camera.h"
#include "modules/model.h"
#include "modules/light.h"
#include "modules/material.h"
#include "modules/filesystem.h"
#include "modules/window.h"
#include "modules/help_overlay.h"

#include <iostream>
#include <iomanip>
#include <sstream>

// callbacks
void framebuffer_size_callback(GLFWwindow* window, int width, int height);
void mouse_callback(GLFWwindow* window, double xpos, double ypos);
// current Mouse position 
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset);
void processInput(GLFWwindow *window);
void updateWindowTitle(GLFWwindow* window);
/* load texture */
unsigned int loadTexture(const char *path, bool gammaCorrection);

/* Geometery Forward Declarations */
void renderSphere();
void renderCube();
void renderQuad();

// settings
const unsigned int SCR_WIDTH = 1280;
const unsigned int SCR_HEIGHT = 720;

// camera
Camera camera(glm::vec3(0.0f, 0.0f, 12.0f));
float lastX = SCR_WIDTH / 2.0;
float lastY = SCR_HEIGHT / 2.0;
bool firstMouse = true;

// timing 
float deltaTime = 0.0f; // time between current frame and last frame
float lastFrame = 0.0f; // time of last frame

// HDR environments
const char* hdrNames[] = {"Newport loft", "Empty workshop", "Thatch chapel"};
const char* hdrPaths[] = {
	"content/images/newport_loft.hdr",
	"content/images/empty_workshop_2k.hdr",
	"content/images/thatch_chapel_2k.hdr"
};
constexpr int envMaps = sizeof(hdrPaths) / sizeof(hdrPaths[0]);
int hdrImage = 0;
bool nextEnvironmentKeyPressed = false;
bool backgroundKeyPressed = false;
bool materialsKeyPressed = false;
bool brdfKeyPressed = false;
bool decreaseMipKeyPressed = false;
bool increaseMipKeyPressed = false;
bool renderMaterials = true;
bool renderBrdfMap = false;
// 0: environment, 1: irradiance, 2: prefilter.
int renderEnvMap = 2;
float prefilterMip = 1.2f;
constexpr unsigned int maxMipLevels = 5;

int nrRows = 7;
int nrColumns = 7;
float spacing = 2.5;

int main()
{
	// glfw: initialize and configure
	// ------------------------------
	glfwInit();
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3); 
	glfwWindowHint(GLFW_SAMPLES, 4); // multisampling MSAA x4
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	//glfwWindowHint(GLFW_RESIZABLE, GL_FALSE);

	#ifdef __APPLE__
		glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE); // uncomment this statement to fix compilation on OS X
	#endif

	// glfw window creation
	// --------------------
	GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "PBR IBL GL", NULL, NULL);
	/* creates and configures default framebuffer */
	
	if (window == NULL)
	{
		std::cout << "Failed to create GLFW window" << std::endl;
		sample_help::shutdown();
		glfwTerminate();
		return -1;
	}

	glfwMakeContextCurrent(window);

	glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
	glfwSetCursorPosCallback(window, mouse_callback);
	glfwSetScrollCallback(window, scroll_callback);

	//tell GLFW to capture our mouse
	glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

	// glad: load all OpenGL function pointers
	// ---------------------------------------
	if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
	{
		std::cout << "Failed to initialize GLAD" << std::endl;
		return -1;
	}

	icon(window);
	sample_help::initialize(window, {
		{"Esc", "Exit sample"},
		{"F2", "Switch to fullscreen"},
		{"Alt + LMB", "Orbit camera"},
		{"Alt + MMB", "Pan camera"},
		{"Alt + RMB", "Dolly camera"},
		{"Mouse wheel", "Zoom camera"},
		{"1 / 2 / 3", "Select HDRI: loft / workshop / chapel"},
		{"N", "Next HDRI"},
		{"M", "Toggle textured materials / sphere grid"},
		{"B", "Show / hide BRDF lookup texture"},
		{"I", "Cycle environment / irradiance / prefilter"},
		{"[ / ]", "Decrease / increase prefilter mip level"}
	});

	updateWindowTitle(window);

	// configure global OpenGL state
	// -----------------------------
	/* DEPTH BUFFER */
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	// enable seamless cubemap sampling for lower mip levels in the pre-filter map.
	//		--> linear interpolation across cubemap faces
	glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

	// build and compile our shader program
	// ------------------------------------
	Shader pbrShader(FileSystem::getSamplePath("shader/pbr.vert").c_str(), FileSystem::getSamplePath("shader/pbr.frag").c_str());
	Shader pbrTexShader(FileSystem::getSamplePath("shader/pbrTex.vert").c_str(), FileSystem::getSamplePath("shader/pbrTex.frag").c_str());
	Shader equirectangulatToCubemapShader(FileSystem::getSamplePath("shader/cubemap.vert").c_str(), FileSystem::getSamplePath("shader/equirectangular_to_cubemap.frag").c_str());
	Shader irradianceShader(FileSystem::getSamplePath("shader/cubemap.vert").c_str(), FileSystem::getSamplePath("shader/irradiance_convolution.frag").c_str());
	Shader prefilterShader(FileSystem::getSamplePath("shader/cubemap.vert").c_str(), FileSystem::getSamplePath("shader/prefilter.frag").c_str());
	Shader brdfShader(FileSystem::getSamplePath("shader/brdf.vert").c_str(), FileSystem::getSamplePath("shader/brdf.frag").c_str());
	Shader backgroundShader(FileSystem::getSamplePath("shader/background.vert").c_str(), FileSystem::getSamplePath("shader/background.frag").c_str());

	Shader brdfDebugShader(FileSystem::getSamplePath("shader/brdf.vert").c_str(), FileSystem::getSamplePath("shader/brdf_debug.frag").c_str());
	brdfDebugShader.use();
	brdfDebugShader.setInt("brdfLUT", 0);

	// textures 
	// --------
	pbrShader.use();
	pbrShader.setInt("irradianceMap", 0);
	pbrShader.setInt("prefilterMap", 1);
	pbrShader.setInt("brdfLUT", 2);
	pbrShader.setVec3("albedo", 0.5f, 0.0f, 0.0f);
	pbrShader.setFloat("ao", 1.0f);

	pbrTexShader.use();
	pbrTexShader.setInt("irradianceMap", 0);
	pbrTexShader.setInt("prefilterMap", 1);
	pbrTexShader.setInt("brdfLUT", 2);
	pbrTexShader.setInt("albedoMap", 3);
	pbrTexShader.setInt("normalMap", 4);
	pbrTexShader.setInt("metallicMap", 5);
	pbrTexShader.setInt("roughnessMap", 6);
	pbrTexShader.setInt("aoMap", 7);

	// load PBR material textures
	// --------------------------
	// rusted iron
	unsigned int ironAlbedoMap = loadTexture(FileSystem::getPath("content/images/rustedIron/albedo.png").c_str(), false);
	unsigned int ironNormalMap = loadTexture(FileSystem::getPath("content/images/rustedIron/normal.png").c_str(), false);
	unsigned int ironMetallicMap = loadTexture(FileSystem::getPath("content/images/rustedIron/metallic.png").c_str(), false);
	unsigned int ironRoughnessMap = loadTexture(FileSystem::getPath("content/images/rustedIron/roughness.png").c_str(), false);
	unsigned int ironAOMap = loadTexture(FileSystem::getPath("content/images/rustedIron/ao.png").c_str(), false);

	// gold
	unsigned int goldAlbedoMap = loadTexture(FileSystem::getPath("content/images/gold/albedo.png").c_str(), false);
	unsigned int goldNormalMap = loadTexture(FileSystem::getPath("content/images/gold/normal.png").c_str(), false);
	unsigned int goldMetallicMap = loadTexture(FileSystem::getPath("content/images/gold/metallic.png").c_str(), false);
	unsigned int goldRoughnessMap = loadTexture(FileSystem::getPath("content/images/gold/roughness.png").c_str(), false);
	unsigned int goldAOMap = loadTexture(FileSystem::getPath("content/images/gold/ao.png").c_str(), false);

	// grass
	unsigned int grassAlbedoMap = loadTexture(FileSystem::getPath("content/images/grass/albedo.png").c_str(), false);
	unsigned int grassNormalMap = loadTexture(FileSystem::getPath("content/images/grass/normal.png").c_str(), false);
	unsigned int grassMetallicMap = loadTexture(FileSystem::getPath("content/images/grass/metallic.png").c_str(), false);
	unsigned int grassRoughnessMap = loadTexture(FileSystem::getPath("content/images/grass/roughness.png").c_str(), false);
	unsigned int grassAOMap = loadTexture(FileSystem::getPath("content/images/grass/ao.png").c_str(), false);

	// plastic
	unsigned int plasticAlbedoMap = loadTexture(FileSystem::getPath("content/images/plastic/albedo.png").c_str(), false);
	unsigned int plasticNormalMap = loadTexture(FileSystem::getPath("content/images/plastic/normal.png").c_str(), false);
	unsigned int plasticMetallicMap = loadTexture(FileSystem::getPath("content/images/plastic/metallic.png").c_str(), false);
	unsigned int plasticRoughnessMap = loadTexture(FileSystem::getPath("content/images/plastic/roughness.png").c_str(), false);
	unsigned int plasticAOMap = loadTexture(FileSystem::getPath("content/images/plastic/ao.png").c_str(), false);

	// wall
	unsigned int wallAlbedoMap = loadTexture(FileSystem::getPath("content/images/wall/albedo.png").c_str(), false);
	unsigned int wallNormalMap = loadTexture(FileSystem::getPath("content/images/wall/normal.png").c_str(), false);
	unsigned int wallMetallicMap = loadTexture(FileSystem::getPath("content/images/wall/metallic.png").c_str(), false);
	unsigned int wallRoughnessMap = loadTexture(FileSystem::getPath("content/images/wall/roughness.png").c_str(), false);
	unsigned int wallAOMap = loadTexture(FileSystem::getPath("content/images/wall/ao.png").c_str(), false);

	backgroundShader.use();
	backgroundShader.setInt("environmentMap", 0);

	// lights
	// ------
	glm::vec3 lightPositions[] = {
		glm::vec3(-10.0f,  10.0f, 10.0f),
		glm::vec3( 10.0f,  10.0f, 10.0f),
		glm::vec3(-10.0f, -10.0f, 10.0f),
		glm::vec3 (10.0f, -10.0f, 10.0f),
	};
	glm::vec3 lightColors[] = {
		glm::vec3(300.0f, 300.0f, 300.0f),
		glm::vec3(300.0f, 300.0f, 300.0f),
		glm::vec3(300.0f, 300.0f, 300.0f),
		glm::vec3(300.0f, 300.0f, 300.0f)
	};

	// pbr: setup framebuffer
	// ----------------------
	unsigned int captureFBO;	// framebuffer object to record each of the 6 times rendering the cube (for each face)
	unsigned int captureRBO;

	glGenFramebuffers(1, &captureFBO);
	glGenRenderbuffers(1, &captureRBO);	// RBOs store render data directly into their buffer

	glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
	glBindRenderbuffer(GL_RENDERBUFFER, captureRBO);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 512, 512);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, captureRBO);

	// Each HDRI owns matching diffuse and specular maps; the BRDF LUT is shared.
	unsigned int envCubemap[envMaps]{};
	unsigned int irradianceMap[envMaps]{};
	unsigned int prefilterMap[envMaps]{};
	for (int envMap = 0; envMap < envMaps; ++envMap)
	{
		const std::string path = FileSystem::getPath(hdrPaths[envMap]);
		std::cout << envMap + 1 << ": " << path << std::endl;
		glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
		glBindRenderbuffer(GL_RENDERBUFFER, captureRBO);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 512, 512);
		// pbr: load the HDR environment map
		// ---------------------------------
		stbi_set_flip_vertically_on_load(true);
		int width, height, nrComponents;
		float* data = stbi_loadf(path.c_str(), &width, &height, &nrComponents, 3);
		unsigned int hdrTexture = 0;
		if (data)
		{
			glGenTextures(1, &hdrTexture);
			glBindTexture(GL_TEXTURE_2D, hdrTexture);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, width, height, 0, GL_RGB, GL_FLOAT, data);	// note: specification texture's data as float

			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

			stbi_image_free(data);
		}
		else {
			std::cerr << "Failed to load HDR image: " << path << std::endl;
			sample_help::shutdown();
			glfwTerminate();
			return -1;
		}

		// pbr: setup cubemap to render to and attach to framebuffer
		// ---------------------------------------------------------
		glGenTextures(1, &envCubemap[envMap]);	// generate Cube-Map texture
		glBindTexture(GL_TEXTURE_CUBE_MAP, envCubemap[envMap]);
		for (unsigned int i = 0; i < 6; ++i)
		{
			glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGB16F, 512, 512, 0, GL_RGB, GL_FLOAT, nullptr);
		}

		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); // enable (trilinear filter) pre-filter mipmap sampling (combatting visible dots artifact)
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

		// pbr: set up projection and view matrices for capturing data onto the 6 cubemap face directions
		// ----------------------------------------------------------------------------------------------
		glm::mat4 captureProjection = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 10.0f);	// using persp. Matrix with 90 degree FOV
		glm::mat4 captureViews[] =
		{
			glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
			glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(-1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
			glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3( 0.0f,  1.0f,  0.0f), glm::vec3(0.0f,  0.0f,  1.0f)),
			glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3( 0.0f, -1.0f,  0.0f), glm::vec3(0.0f,  0.0f, -1.0f)),
			glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3( 0.0f,  0.0f,  1.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
			glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3( 0.0f,  0.0f, -1.0f), glm::vec3(0.0f, -1.0f,  0.0f))
		};	// setting up 6 different view matrices facing ech side of the cube

		// pbr: convert HDR equirectangular environment map to cubemap equivalent
		// ----------------------------------------------------------------------
		equirectangulatToCubemapShader.use();
		equirectangulatToCubemapShader.setInt("equirectangularMap", 0);
		equirectangulatToCubemapShader.setMat4("projection", captureProjection);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, hdrTexture);

		glViewport(0, 0, 512, 512);	// don't forget to configure the viewport to the capture dimensions; note dimension match the envCubeMap setup
		glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
		for (unsigned int i = 0; i < 6; i++)	// render for 6 faces, switch around the cube
		{
			equirectangulatToCubemapShader.setMat4("view", captureViews[i]);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, envCubemap[envMap], 0);	// change color attachment each time
			glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

			renderCube();	// render unit cube
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		glDeleteTextures(1, &hdrTexture);

		// then let OpenGL generate mipmaps from first mip face (combatting visible dots artifact)
		glBindTexture(GL_TEXTURE_CUBE_MAP, envCubemap[envMap]);
		glGenerateMipmap(GL_TEXTURE_CUBE_MAP);

		// pbr: create an irradiance cubemap, and re-scale capture FBO to irradiance scale.
		// --------------------------------------------------------------------------------
		glGenTextures(1, &irradianceMap[envMap]);
		glBindTexture(GL_TEXTURE_CUBE_MAP, irradianceMap[envMap]);
		for (unsigned int i = 0; i < 6; ++i)
		{
			glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGB16F, 32, 32, 0, GL_RGB, GL_FLOAT, nullptr);
		}
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

		glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
		glBindRenderbuffer(GL_RENDERBUFFER, captureRBO);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 32, 32);	// use render Buffer for Depth
		// 32x32 resolution is enough since the map doesnt have to store a lot of high frequency details

		// pbr: solve diffuse integral by convolution to create an irradieance (cube)map.
		// ------------------------------------------------------------------------------
		irradianceShader.use();
		irradianceShader.setInt("environmentMap", 0);
		irradianceShader.setMat4("projection", captureProjection);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_CUBE_MAP, envCubemap[envMap]);	// bind converted cubemap

		glViewport(0, 0, 32, 32);	// don't forget to configure the viewport to the capture dimensions; note dimension fits the irradiance map
		glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
		for (unsigned int i = 0; i < 6; ++i)	// convolute the environment map for each side of the new cube
		{
			irradianceShader.setMat4("view", captureViews[i]);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, irradianceMap[envMap], 0);
			glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

			renderCube();
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		// pbr: create a pre-filter cubemap, and re-scale capture FBO to pre-filter scale.
		// --------------------------------------------------------------------------------
		glGenTextures(1, &prefilterMap[envMap]);
		glBindTexture(GL_TEXTURE_CUBE_MAP, prefilterMap[envMap]);
		for (unsigned int i = 0; i < 6; ++i)
		{
			// NOTE: resolution of 128x128; may increase witha  larger number of smooth materials
			glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGB16F, 128, 128, 0, GL_RGB, GL_FLOAT, nullptr);
		}
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); // be sure to set minifcation filter to mip_linear
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		// generate mipmaps for the cubemap so OpenGL automatically allocates the required memory.
		glGenerateMipmap(GL_TEXTURE_CUBE_MAP);

		// pbr: run a quasi monte-carlo simulation on the environment lighting to create a prefilter (cube)map.
		// ----------------------------------------------------------------------------------------------------
		prefilterShader.use();
		prefilterShader.setInt("environmentMap", 0);
		prefilterShader.setMat4("projection", captureProjection);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_CUBE_MAP, envCubemap[envMap]);

		glBindFramebuffer(GL_FRAMEBUFFER, captureFBO); // frame buffer
		for (unsigned int mip = 0; mip < maxMipLevels; ++mip)
		{
			// NOTE: each allocated mipmap level must have a consistent size, relative
			// to the one before it.
			// The width/height/depth of a mipmap level is the width/height/depth of the base level/2^k. (= level*0.5^k)
			// where k is the mimap level. (k=0 -> base level)
			// reisze framebuffer according to mip-level size.
			unsigned int mipWidth = 128 * std::pow(0.5, mip);
			unsigned int mipHeight = 128 * std::pow(0.5, mip);
			glBindRenderbuffer(GL_RENDERBUFFER, captureRBO);
			glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, mipWidth, mipHeight); // allocate
			glViewport(0, 0, mipWidth, mipHeight); // set viewport accordingly

			float roughness = (float)mip / (float)(maxMipLevels - 1);	// vary roughness over multiple mipmap levels
			prefilterShader.setFloat("roughness", roughness);			// pass roughness in
			for (unsigned int i = 0; i < 6; ++i)						// render for all sides of the cubemap
			{
				prefilterShader.setMat4("view", captureViews[i]);
				glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, prefilterMap[envMap], mip);
				// bind texture to framebuffer, last parameter specifies the mimap level

				glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);	// clear color and frambuffer
				renderCube();
			}
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

	}

	// pbr: generate a 2D LUT from the BRDF equations used.
	// ----------------------------------------------------
	unsigned int brdfLUTTexture;
	glGenTextures(1, &brdfLUTTexture);

	// pre-allocate enough memory for the LUT texture.
	glBindTexture(GL_TEXTURE_2D, brdfLUTTexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, 512, 512, 0, GL_RG, GL_FLOAT, 0); // generate 2D (only red and green channel) texture of a 512x512 resolution with 16-bit floating format precision
	// be sure to set wrapping mode to GL_CLAMP_TO_EDGE
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); // Note CLAMP TO EDGE! prevent edge sampling artifacts
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); // Note CLAMP TO EDGE! prevent edge sampling artifacts
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

	// then re-configure capture framebuffer object and render screen-space quad with BRDF shader.
	glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);	// reuse FBO
	glBindRenderbuffer(GL_RENDERBUFFER, captureRBO);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 512, 512);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, brdfLUTTexture, 0);

	glViewport(0, 0, 512, 512);
	brdfShader.use();
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	renderQuad();	// run over a NDC screen-space quad

	glBindFramebuffer(GL_FRAMEBUFFER, 0);


	// initialize static shader uniforms before rendering
	// --------------------------------------------------
	glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom), (float)SCR_WIDTH / (float)SCR_HEIGHT, 0.1f, 100.0f);
	pbrShader.use();
	pbrShader.setMat4("projection", projection);

	pbrTexShader.use();
	pbrTexShader.setMat4("projection", projection);

	backgroundShader.use();
	backgroundShader.setMat4("projection", projection);

	// then before rendering, configure the viewport to the original framebuffer's screen dimensions
	int scrWidth, scrHeight;
	glfwGetFramebufferSize(window, &scrWidth, &scrHeight);
	glViewport(0, 0, scrWidth, scrHeight);

	// render loop
	// -----------
	while (!glfwWindowShouldClose(window))
	{
		// Set frame time
		GLfloat currentFrame = glfwGetTime();
		deltaTime = currentFrame - lastFrame;
		lastFrame = currentFrame;

		// Check and call events
		processInput(window);

		// render
		// ------
		glClearColor(0.2f, 0.3f, 0.3f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		// render scene, supplying the convoluted irradiance map to the final shader.
		// ------------------------------------------------------------------------------------------
		glm::mat4 view = camera.GetViewMatrix();

		pbrShader.use();
		pbrShader.setMat4("view", view);
		pbrShader.setVec3("camPos", camera.Position);

		pbrTexShader.use();
		pbrTexShader.setMat4("view", view);
		pbrTexShader.setVec3("camPos", camera.Position);

		for (Shader* shader : {&pbrShader, &pbrTexShader})
		{
			shader->use();
			for (unsigned int i = 0; i < 4; ++i)
			{
				shader->setVec3("lightPositions[" + std::to_string(i) + "]", lightPositions[i]);
				shader->setVec3("lightColors[" + std::to_string(i) + "]", lightColors[i]);
			}
		}

		// bind pre-computed IBL data
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_CUBE_MAP, irradianceMap[hdrImage]);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_CUBE_MAP, prefilterMap[hdrImage]);
		glActiveTexture(GL_TEXTURE2);
		glBindTexture(GL_TEXTURE_2D, brdfLUTTexture);

		glm::mat4 model = glm::mat4(1.0f);
		if (renderMaterials)
		{
			pbrTexShader.use();
			// rusted iron
			glActiveTexture(GL_TEXTURE3);
			glBindTexture(GL_TEXTURE_2D, ironAlbedoMap);
			glActiveTexture(GL_TEXTURE4);
			glBindTexture(GL_TEXTURE_2D, ironNormalMap);
			glActiveTexture(GL_TEXTURE5);
			glBindTexture(GL_TEXTURE_2D, ironMetallicMap);
			glActiveTexture(GL_TEXTURE6);
			glBindTexture(GL_TEXTURE_2D, ironRoughnessMap);
			glActiveTexture(GL_TEXTURE7);
			glBindTexture(GL_TEXTURE_2D, ironAOMap);

			model = glm::mat4(1.0f);
			model = glm::translate(model, glm::vec3(-5.0, 0.0, 2.0));
			pbrTexShader.setMat4("model", model);
			renderSphere();

			// gold
			glActiveTexture(GL_TEXTURE3);
			glBindTexture(GL_TEXTURE_2D, goldAlbedoMap);
			glActiveTexture(GL_TEXTURE4);
			glBindTexture(GL_TEXTURE_2D, goldNormalMap);
			glActiveTexture(GL_TEXTURE5);
			glBindTexture(GL_TEXTURE_2D, goldMetallicMap);
			glActiveTexture(GL_TEXTURE6);
			glBindTexture(GL_TEXTURE_2D, goldRoughnessMap);
			glActiveTexture(GL_TEXTURE7);
			glBindTexture(GL_TEXTURE_2D, goldAOMap);

			model = glm::mat4(1.0f);
			model = glm::translate(model, glm::vec3(-3.0, 0.0, 2.0));
			pbrTexShader.setMat4("model", model);
			renderSphere();

			// grass
			glActiveTexture(GL_TEXTURE3);
			glBindTexture(GL_TEXTURE_2D, grassAlbedoMap);
			glActiveTexture(GL_TEXTURE4);
			glBindTexture(GL_TEXTURE_2D, grassNormalMap);
			glActiveTexture(GL_TEXTURE5);
			glBindTexture(GL_TEXTURE_2D, grassMetallicMap);
			glActiveTexture(GL_TEXTURE6);
			glBindTexture(GL_TEXTURE_2D, grassRoughnessMap);
			glActiveTexture(GL_TEXTURE7);
			glBindTexture(GL_TEXTURE_2D, grassAOMap);

			model = glm::mat4(1.0f);
			model = glm::translate(model, glm::vec3(-1.0, 0.0, 2.0));
			pbrTexShader.setMat4("model", model);
			renderSphere();

			// plastic
			glActiveTexture(GL_TEXTURE3);
			glBindTexture(GL_TEXTURE_2D, plasticAlbedoMap);
			glActiveTexture(GL_TEXTURE4);
			glBindTexture(GL_TEXTURE_2D, plasticNormalMap);
			glActiveTexture(GL_TEXTURE5);
			glBindTexture(GL_TEXTURE_2D, plasticMetallicMap);
			glActiveTexture(GL_TEXTURE6);
			glBindTexture(GL_TEXTURE_2D, plasticRoughnessMap);
			glActiveTexture(GL_TEXTURE7);
			glBindTexture(GL_TEXTURE_2D, plasticAOMap);

			model = glm::mat4(1.0f);
			model = glm::translate(model, glm::vec3(1.0, 0.0, 2.0));
			pbrTexShader.setMat4("model", model);
			renderSphere();

			// wall
			glActiveTexture(GL_TEXTURE3);
			glBindTexture(GL_TEXTURE_2D, wallAlbedoMap);
			glActiveTexture(GL_TEXTURE4);
			glBindTexture(GL_TEXTURE_2D, wallNormalMap);
			glActiveTexture(GL_TEXTURE5);
			glBindTexture(GL_TEXTURE_2D, wallMetallicMap);
			glActiveTexture(GL_TEXTURE6);
			glBindTexture(GL_TEXTURE_2D, wallRoughnessMap);
			glActiveTexture(GL_TEXTURE7);
			glBindTexture(GL_TEXTURE_2D, wallAOMap);

			model = glm::mat4(1.0f);
			model = glm::translate(model, glm::vec3(3.0, 0.0, 2.0));
			pbrTexShader.setMat4("model", model);
			renderSphere();
		}
		else
		{
			pbrShader.use();
			// render rows*column number of spheres with material properties defined by textures (they all have the same material properties)
			for (int row = 0; row < nrRows; ++row)
			{
				pbrShader.setFloat("metallic", (float)row / (float)nrRows);
				for (int col = 0; col < nrColumns; ++col)
				{
					// we clamp the roughness to 0.025 - 1.0 as perfectly smooth surfaces (roughness of 0.0) tend to look a bit off
					// on direct lighting.
					pbrShader.setFloat("roughness", glm::clamp((float)col / (float)nrColumns, 0.05f, 1.0f));

					model = glm::mat4(1.0f);
					model = glm::translate(model, glm::vec3(
						(float)(col - (nrColumns / 2)) * spacing,
						(float)(row - (nrRows / 2)) * spacing,
						-2.0f
					));
					pbrShader.setMat4("model", model);
					renderSphere();
				}
			}
		}

		pbrShader.use();

		// render light source (simply re-render sphere at light positions)
		// this looks a bit off as we use the same shader, but it'll make their positions obvious and 
		// keeps the codeprint small.
		for (unsigned int i = 0; i < sizeof(lightPositions) / sizeof(lightPositions[0]); ++i)
		{
			pbrShader.setFloat("metallic", 0.0f);
			pbrShader.setFloat("roughness", 1.0f);
			glm::vec3 newPos = lightPositions[i] + glm::vec3(std::sin(glfwGetTime() * 5.0) * 5.0, 0.0, 0.0);
			newPos = lightPositions[i];
			pbrShader.setVec3("lightPositions[" + std::to_string(i) + "]", newPos);
			pbrShader.setVec3("lightColors[" + std::to_string(i) + "]", lightColors[i]);

			model = glm::mat4(1.0f);
			model = glm::translate(model, newPos);
			model = glm::scale(model, glm::vec3(0.5f));
			pbrShader.setMat4("model", model);
			renderSphere();
		}

		// render skybox (render as last to prevent overdraw)
		backgroundShader.use();
		backgroundShader.setMat4("view", view);

		glActiveTexture(GL_TEXTURE0);
		backgroundShader.setFloat("mipmap", renderEnvMap == 2 ? prefilterMip : 0.0f);
		if (renderEnvMap == 0)
			glBindTexture(GL_TEXTURE_CUBE_MAP, envCubemap[hdrImage]);
		else if (renderEnvMap == 1)
			glBindTexture(GL_TEXTURE_CUBE_MAP, irradianceMap[hdrImage]);
		else
			glBindTexture(GL_TEXTURE_CUBE_MAP, prefilterMap[hdrImage]);
		renderCube();

		// Display the precomputed LUT without re-running its integration each frame.
		if (renderBrdfMap)
		{
			glDisable(GL_DEPTH_TEST);
			brdfDebugShader.use();
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, brdfLUTTexture);
			renderQuad();
			glEnable(GL_DEPTH_TEST);
		}

		// glfw: swap buffers and poll IO events (keys pressed/released, mouse moved etc.)
		// -------------------------------------------------------------------------------
		sample_help::render();
		glfwSwapBuffers(window);
		glfwPollEvents();
	}

	glDeleteTextures(envMaps, envCubemap);
	glDeleteTextures(envMaps, irradianceMap);
	glDeleteTextures(envMaps, prefilterMap);
	glDeleteTextures(1, &brdfLUTTexture);
	glDeleteRenderbuffers(1, &captureRBO);
	glDeleteFramebuffers(1, &captureFBO);

	// glfw: terminate, clearing all previously allocated GLFW resources.
	// ------------------------------------------------------------------
	sample_help::shutdown();
	glfwTerminate();
	return 0;
}


// optional: de-allocate all resources once they've outlived their purpose:
// ------------------------------------------------------------------------


// process all input: query GLFW whether relevant keys are pressed/released this frame and react accordingly
// ---------------------------------------------------------------------------------------------------------
void processInput(GLFWwindow *window)
{	

	if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
		glfwSetWindowShouldClose(window, true);


	if (glfwGetKey(window, GLFW_KEY_F2) == GLFW_PRESS)
	{
		const GLFWvidmode* mode = glfwGetVideoMode(glfwGetPrimaryMonitor());
		glfwSetWindowMonitor(window, glfwGetPrimaryMonitor(), 0, 0, mode->width, mode->height, mode->refreshRate);
	}

	const int previousHdrImage = hdrImage;
	if (glfwGetKey(window, GLFW_KEY_1) == GLFW_PRESS)
		hdrImage = 0;
	if (glfwGetKey(window, GLFW_KEY_2) == GLFW_PRESS)
		hdrImage = 1;
	if (glfwGetKey(window, GLFW_KEY_3) == GLFW_PRESS)
		hdrImage = 2;
	bool changed = hdrImage != previousHdrImage;

	if (glfwGetKey(window, GLFW_KEY_N) == GLFW_PRESS && !nextEnvironmentKeyPressed)
	{
		hdrImage = (hdrImage + 1) % envMaps;
		nextEnvironmentKeyPressed = true;
		changed = true;
	}
	if (glfwGetKey(window, GLFW_KEY_N) == GLFW_RELEASE)
		nextEnvironmentKeyPressed = false;

	if (glfwGetKey(window, GLFW_KEY_M) == GLFW_PRESS && !materialsKeyPressed)
	{
		renderMaterials = !renderMaterials;
		materialsKeyPressed = true;
		changed = true;
	}
	if (glfwGetKey(window, GLFW_KEY_M) == GLFW_RELEASE)
		materialsKeyPressed = false;

	if (glfwGetKey(window, GLFW_KEY_B) == GLFW_PRESS && !brdfKeyPressed)
	{
		renderBrdfMap = !renderBrdfMap;
		brdfKeyPressed = true;
		changed = true;
	}
	if (glfwGetKey(window, GLFW_KEY_B) == GLFW_RELEASE)
		brdfKeyPressed = false;

	if (glfwGetKey(window, GLFW_KEY_I) == GLFW_PRESS && !backgroundKeyPressed)
	{
		renderEnvMap = (renderEnvMap + 1) % 3;
		backgroundKeyPressed = true;
		changed = true;
	}
	if (glfwGetKey(window, GLFW_KEY_I) == GLFW_RELEASE)
		backgroundKeyPressed = false;

	if (glfwGetKey(window, GLFW_KEY_LEFT_BRACKET) == GLFW_PRESS && !decreaseMipKeyPressed)
	{
		prefilterMip = glm::clamp(prefilterMip - 0.2f, 0.0f, float(maxMipLevels - 1));
		decreaseMipKeyPressed = true;
		changed = true;
	}
	if (glfwGetKey(window, GLFW_KEY_LEFT_BRACKET) == GLFW_RELEASE)
		decreaseMipKeyPressed = false;

	if (glfwGetKey(window, GLFW_KEY_RIGHT_BRACKET) == GLFW_PRESS && !increaseMipKeyPressed)
	{
		prefilterMip = glm::clamp(prefilterMip + 0.2f, 0.0f, float(maxMipLevels - 1));
		increaseMipKeyPressed = true;
		changed = true;
	}
	if (glfwGetKey(window, GLFW_KEY_RIGHT_BRACKET) == GLFW_RELEASE)
		increaseMipKeyPressed = false;

	if (changed)
		updateWindowTitle(window);

}

void updateWindowTitle(GLFWwindow* window)
{
	const char* backgrounds[] = {"Environment", "Irradiance", "Prefilter"};
	std::ostringstream title;
	title << "PBR - Specular IBL | " << hdrNames[hdrImage]
		<< " | " << (renderMaterials ? "Materials" : "Sphere grid")
		<< " | " << backgrounds[renderEnvMap];
	if (renderEnvMap == 2)
		title << " mip " << std::fixed << std::setprecision(1) << prefilterMip;
	if (renderBrdfMap)
		title << " | BRDF LUT";
	glfwSetWindowTitle(window, title.str().c_str());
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
	glViewport(0, 0, width, height);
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

// renders (and builds at first invocation) a sphere
// -------------------------------------------------
unsigned int sphereVAO = 0;
unsigned int indexCount;
void renderSphere()
{
	if (sphereVAO == 0)
	{
		glGenVertexArrays(1, &sphereVAO);

		unsigned int vbo, ebo;
		glGenBuffers(1, &vbo);
		glGenBuffers(1, &ebo);

		std::vector<glm::vec3> positions;
		std::vector<glm::vec2> uv;
		std::vector<glm::vec3> normals;
		std::vector<unsigned int> indices;

		const unsigned int X_SEGMENTS = 64;
		const unsigned int Y_SEGMENTS = 64;
		const float PI = 3.14159265359;
		for (unsigned int y = 0; y <= Y_SEGMENTS; ++y)
		{
			for (unsigned int x = 0; x <= X_SEGMENTS; ++x)
			{
				float xSegment = (float)x / (float)X_SEGMENTS;
				float ySegment = (float)y / (float)Y_SEGMENTS;
				float xPos = std::cos(xSegment * 2.0f * PI) * std::sin(ySegment * PI);
				float yPos = std::cos(ySegment * PI);
				float zPos = std::sin(xSegment * 2.0f * PI) * std::sin(ySegment * PI);

				positions.push_back(glm::vec3(xPos, yPos, zPos));
				uv.push_back(glm::vec2(xSegment, ySegment));
				normals.push_back(glm::vec3(xPos, yPos, zPos));
			}
		}

		bool oddRow = false;
		for (int y = 0; y < Y_SEGMENTS; ++y)
		{
			if (!oddRow) // even rows: y == 0, y == 2; and so on
			{
				for (int x = 0; x <= X_SEGMENTS; ++x)
				{
					indices.push_back(y * (X_SEGMENTS + 1) + x);
					indices.push_back((y + 1) * (X_SEGMENTS + 1) + x);
				}
			}
			else
			{
				for (int x = X_SEGMENTS; x >= 0; --x)
				{
					indices.push_back((y + 1) * (X_SEGMENTS + 1) + x);
					indices.push_back(y * (X_SEGMENTS + 1) + x);
				}
			}
			oddRow = !oddRow;
		}
		indexCount = indices.size();

		std::vector<float> data;
		for (int i = 0; i < positions.size(); ++i)
		{
			data.push_back(positions[i].x);
			data.push_back(positions[i].y);
			data.push_back(positions[i].z);
			if (uv.size() > 0)
			{
				data.push_back(uv[i].x);
				data.push_back(uv[i].y);
			}
			if (normals.size() > 0)
			{
				data.push_back(normals[i].x);
				data.push_back(normals[i].y);
				data.push_back(normals[i].z);
			}
		}
		glBindVertexArray(sphereVAO);
		glBindBuffer(GL_ARRAY_BUFFER, vbo);
		glBufferData(GL_ARRAY_BUFFER, data.size() * sizeof(float), &data[0], GL_STATIC_DRAW);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), &indices[0], GL_STATIC_DRAW);
		float stride = (3 + 2 + 3) * sizeof(float);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)0);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, (void*)(5 * sizeof(float)));
	}

	glBindVertexArray(sphereVAO);
	glDrawElements(GL_TRIANGLE_STRIP, indexCount, GL_UNSIGNED_INT, 0);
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
