#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <vector>

// Software virtual memory: no sparse-texture extension or full virtual depth
// texture is needed. A layer of a small depth array backs each resident page.
namespace virtual_shadow
{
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

inline int rowOffset(int mip)
{
    // Stack the mip grids in the page-table texture: their first rows are
    // 0, 64, 96, 112, 120, 124, 126 (sum of all preceding grid heights).
    return 2 * VirtualPages - (2 * VirtualPages >> mip);
}

class Cache
{
public:
    GLuint depth = 0, table = 0, framebuffer = 0;
    std::vector<Page> pages;
    // Reverse mapping: physical slot -> virtual page index. Eviction uses this
    // to invalidate the old page before assigning its layer to a new region.
    std::array<int, Capacity> owners{};
    int rendered = 0, pending = 0, requested = 0, evictions = 0;
    unsigned long long frame = 0;

    int index(int mip, int x, int y) const { return offsets[mip] + y * (VirtualPages >> mip) + x; }
    int resident() const { return static_cast<int>(std::count_if(owners.begin(), owners.end(), [](int p) { return p >= 0; })); }

    void initialize()
    {
        for (int mip = 0; mip < Levels; ++mip)
        {
            offsets[mip] = static_cast<int>(pages.size());
            const int side = VirtualPages >> mip;
            for (int y = 0; y < side; ++y)
                for (int x = 0; x < side; ++x)
                    pages.push_back({x, y, mip});
        }
        glGenTextures(1, &depth);
        glBindTexture(GL_TEXTURE_2D_ARRAY, depth);
        // All layers have the same size, even when they represent different
        // virtual mips. Coarser pages cover more world space per stored texel.
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT32F, PageSize, PageSize, Capacity, 0,
                     GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenTextures(1, &table);
        glBindTexture(GL_TEXTURE_2D, table);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32I, VirtualPages, TableHeight, 0, GL_RED_INTEGER, GL_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depth, 0, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Virtual shadow depth framebuffer is incomplete");
        for (int layer = 0; layer < Capacity; ++layer)
        {
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depth, 0, layer);
            glClear(GL_DEPTH_BUFFER_BIT);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        clear();
    }

    void clear()
    {
        // Invalidate ownership rather than clearing every depth layer. Old
        // pixels are unreachable, and render() clears a layer before reuse.
        owners.fill(-1);
        for (auto &page : pages)
        {
            page.slot = -1;
            page.lastUsed = 0;
        }
        publish();
    }

    // Feedback contains light UV, desired mip, and a validity flag. Weight
    // parents less heavily, so they provide useful intermediate fallback while
    // frequently visible fine pages win most of the bounded working set.
    void request(const std::vector<glm::vec4> &feedback)
    {
        for (auto &page : pages)
            page.demand = 0;
        for (const auto &pixel : feedback)
        {
            if (pixel.w < 0.5f || pixel.x < 0 || pixel.y < 0 || pixel.x >= 1 || pixel.y >= 1)
                continue;
            const int desired = std::clamp(static_cast<int>(pixel.z), 0, Levels - 1);
            float weight = 1;
            for (int mip = desired; mip < Levels; ++mip, weight *= 0.25f)
            {
                const int side = VirtualPages >> mip;
                // floor(UV * grid size) selects the page containing this visible
                // receiver. Repeating at coarser grids also requests its parents.
                pages[index(mip, static_cast<int>(pixel.x * side), static_cast<int>(pixel.y * side))].demand += weight;
            }
        }
    }

    void update(int budget, bool streaming, const std::function<void(const glm::mat4 &)> &draw)
    {
        ++frame;
        rendered = pending = requested = 0;
        const int root = index(Levels - 1, 0, 0);
        // The root is pinned and refreshed even when streaming is paused. Never
        // publish an unrendered page; a cleared cache still has valid shadows.
        if (pages[root].slot < 0)
        {
            owners[0] = root;
            pages[root].slot = 0;
            render(root, draw);
        }
        std::vector<int> wanted;
        for (int i = 0; i < static_cast<int>(pages.size()); ++i)
            if (i != root && pages[i].demand > 0)
                wanted.push_back(i);
        requested = static_cast<int>(wanted.size());
        std::sort(wanted.begin(), wanted.end(), [&](int a, int b) {
            if (pages[a].demand != pages[b].demand)
                return pages[a].demand > pages[b].demand;
            return a < b; // Stable working set when scores tie.
        });
        // Only the best Capacity-1 pages are admitted. Protect the entire chosen
        // set before allocating, preventing same-frame and steady-view thrashing.
        wanted.resize(std::min(wanted.size(), static_cast<size_t>(Capacity - 1)));
        std::vector<bool> protectedPage(pages.size(), false);
        protectedPage[root] = true;
        for (int id : wanted)
        {
            protectedPage[id] = true;
            if (pages[id].slot >= 0)
                pages[id].lastUsed = frame;
        }
        int detailRendered = 0;
        for (int id : wanted)
        {
            if (pages[id].slot >= 0)
                continue;
            if (!streaming || detailRendered >= budget)
            {
                ++pending;
                continue;
            }
            int slot = -1;
            // Prefer a free layer; otherwise keep the least recently used
            // candidate outside this frame's protected working set. Slot 0
            // never participates because it holds the fallback root.
            for (int s = 1; s < Capacity; ++s)
                if (owners[s] < 0 || (!protectedPage[owners[s]] &&
                    (slot < 0 || pages[owners[s]].lastUsed < pages[owners[slot]].lastUsed)))
                {
                    slot = s;
                    if (owners[s] < 0)
                        break;
                }
            if (slot < 0)
                throw std::runtime_error("No unprotected shadow page available");
            if (owners[slot] >= 0)
            {
                pages[owners[slot]].slot = -1;
                ++evictions;
            }
            owners[slot] = id;
            pages[id].slot = slot;
            pages[id].lastUsed = frame;
            render(id, draw);
            ++detailRendered;
        }
        publish();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void destroy()
    {
        glDeleteTextures(1, &depth);
        glDeleteTextures(1, &table);
        glDeleteFramebuffers(1, &framebuffer);
    }

private:
    std::array<int, Levels> offsets{};

    void render(int id, const std::function<void(const glm::mat4 &)> &draw)
    {
        const auto &page = pages[id];
        const float side = static_cast<float>(VirtualPages >> page.mip);
        // A virtual page spans 2/side in the full light's [-1,1] clip range.
        // Scale by side, then shift its center to zero to fill this layer.
        // Leave z and w unchanged: all pages must store comparable light depths.
        glm::mat4 crop(1);
        crop[0][0] = crop[1][1] = side;
        crop[3][0] = side - 1 - 2 * page.x;
        crop[3][1] = side - 1 - 2 * page.y;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depth, 0, page.slot);
        glViewport(0, 0, PageSize, PageSize);
        glClear(GL_DEPTH_BUFFER_BIT);
        draw(crop);
        ++rendered;
    }

    void publish()
    {
        // Zero-initialization marks absent pages. Store slot + 1 so physical
        // layer 0 remains distinguishable from an unmapped virtual address.
        std::array<int, VirtualPages * TableHeight> entries{};
        for (const auto &page : pages)
            entries[(rowOffset(page.mip) + page.y) * VirtualPages + page.x] = page.slot + 1;
        glBindTexture(GL_TEXTURE_2D, table);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, VirtualPages, TableHeight, GL_RED_INTEGER, GL_INT, entries.data());
    }
};
} // namespace virtual_shadow
