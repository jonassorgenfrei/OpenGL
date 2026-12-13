#pragma once

#include <GLFW/glfw3.h>
#include <array>

namespace pbr
{
struct Environment
{
	const char* name;
	const char* path;
};

inline constexpr Environment environments[] = {
	{"Newport loft", "content/images/newport_loft.hdr"},
	{"Empty workshop", "content/images/empty_workshop_2k.hdr"},
	{"Thatch chapel", "content/images/thatch_chapel_2k.hdr"}
};
inline constexpr int environmentCount = sizeof(environments) / sizeof(environments[0]);

// Poll each key once per frame: holding a key produces one action until released.
class EnvironmentControls
{
public:
	int selected = 0;

	bool pressed(GLFWwindow* window, int key)
	{
		const bool down = glfwGetKey(window, key) == GLFW_PRESS;
		const bool edge = down && !keysDown[key];
		keysDown[key] = down;
		return edge;
	}

	bool update(GLFWwindow* window)
	{
		const int previous = selected;
		for (int i = 0; i < environmentCount; ++i)
			if (pressed(window, GLFW_KEY_1 + i))
				selected = i;
		if (pressed(window, GLFW_KEY_N))
			selected = (selected + 1) % environmentCount;
		return selected != previous;
	}

private:
	std::array<bool, GLFW_KEY_LAST + 1> keysDown{};
};
}
