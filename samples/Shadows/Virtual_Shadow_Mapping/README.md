# Virtual / Adaptive Shadow Mapping

A small OpenGL 3.3 example of demand-driven shadow pages and adaptive shadow
resolution. It follows the repository's `src/` and `shader/` structure, CMake
sample registration, and shared `Camera`, `Shader`, `FileSystem`, window, input,
text, and help modules. The scene uses procedural boxes and rails on a floor,
so it needs no new model or texture assets.

Like the other shadow examples, `main.cpp` shows initialization, framebuffer
setup, the render loop, and cleanup directly in `main()`. Numbered steps expose
feedback, page requests, allocation/eviction, depth rendering, table publication,
and final lighting in execution order. Only input, repeated scene drawing,
small indexing, and diagnostic helpers are defined below `main()`; page and
scene records are plain structs.

## Build and run

Configure the repository using either workflow in the [root README](../../../README.md),
then build the `Virtual_Shadow_Mapping` target:

```powershell
cmake --build build/windows --config Release --target Virtual_Shadow_Mapping --parallel 2
.\bin\Shadows\Release\Virtual_Shadow_Mapping.exe
```

On Linux/macOS, use your configured build directory and launch
`bin/Shadows/Virtual_Shadow_Mapping`. Only core OpenGL 3.3 features are used;
sparse textures, compute shaders, and vendor extensions are unnecessary.

## What to try

1. Let the initial camera settle. The rendered-page counter falls to zero;
   lighting continues to reuse cached depth.
2. Press **V**. Green through purple identifies fine through coarse resident
   mips. Orange marks a receiver using a coarser page than requested. Dark lines
   mark page edges.
3. Press **T** to compare adaptive resolution, finest-level virtual requests,
   and coarse-only shadows. Finest-level requests increase cache pressure;
   they do not allocate a complete 8192-square depth map.
4. Pause streaming with **Space**, clear with **C**, and move. Shadows still
   resolve through the coarse root. Resume to see detail pages arrive.
5. Press **B** to compare 1, 8, and 32 newly rendered detail pages per frame.
   Press **L** to change the light; its cached projections must be invalidated.
6. Use **N** to inspect the page table at different mip levels. Colored cells
   are resident; dark cells are absent. Matching physical slots retain stable
   colors. The lower panel lays out the 64 physical depth-array layers in an
   8 x 8 grid; unused slots are dark.

| Control | Action |
| --- | --- |
| WASD | Move forward, left, backward, right |
| Q / E | Move down / up |
| Hold right mouse button | Look around |
| Mouse wheel | Change camera field of view |
| R | Reset camera |
| T | Adaptive / finest virtual / coarse only |
| V | Show mip and fallback colors |
| F | Show / hide page-table and physical-cache panels |
| N | Cycle page-table mip, 0 through 6 |
| Space | Pause / resume detail streaming |
| C | Clear cached shadow pages |
| B | Detail render budget, 1 / 8 / 32 pages |
| L | Switch light direction and invalidate all cached pages |
| [ / ] | Request finer / coarser detail (LOD bias) |
| H / Esc | Help / exit |

## Rendering steps

1. **Visible receiver feedback.** Render the scene from the camera into a small
   RGBA32F framebuffer (at most 320 pixels on either side), with a depth buffer
   for visibility. Valid fragments write
   their light-space UV and requested mip. Derivatives estimate the light-space
   footprint of a camera pixel. They are scaled to compensate for the reduced
   feedback resolution. The finest-virtual and coarse modes override mip choice.
2. **CPU page requests.** Synchronously read feedback, accumulate per-page
   demand, and request ancestors at successively smaller weights. Select the
   63 highest-scoring detail pages. The coarse root is permanently pinned to
   slot 0. Ties use page index for a deterministic working set. All selected
   resident pages are protected before allocation; least-recently-used pages
   outside this set can be evicted. This prevents a stationary overloaded view
   from repeatedly evicting and redrawing its own pages.
3. **Render new depth pages.** Each admitted page gets one 128 x 128 layer of a
   `GL_DEPTH_COMPONENT32F` texture array. A crop matrix maps its rectangle of the
   full directional-light projection onto that layer. Every page includes all
   potential scene casters, including off-camera geometry. Existing pages are
   reused. The detail budget limits rendering work; restoring an invalidated root
   can add one extra page render.
4. **Publish the page table.** A 64 x 127 `GL_R32I` texture stores the seven mip
   grids in vertically stacked bands. Zero means absent; positive values encode
   physical layer + 1. Mip `m` has `64 >> m` pages on each side and starts at
   row `128 - (128 >> m)`. A page becomes visible in the table after rendering.
5. **Shade through virtual addresses.** Resolve the receiver's requested page,
   walk toward coarser mips if absent, then compare against its physical depth.
   Each of the 3 x 3 PCF taps resolves its own virtual address, so crossing a page
   boundary never reads an unrelated physical neighbor. Bias grows with mip and
   surface slope. Outside the fixed light volume, direct lighting is unshadowed.

The CPU allocator and cropped-page rendering appear directly in `main()`.
The feedback and scene fragment shaders show mip selection and virtual address
translation explicitly. Constants such as page size, mip count, and grid size
are intentionally fixed and must be kept consistent in `main.cpp` and the shaders.

## Memory and scope

An 8192 x 8192 32-bit depth image would consume **256 MiB** at its finest level.
This example allocates **4 MiB** for 64 physical depth pages and **31.75 KiB**
for the page table. The virtual depth image is never allocated. These figures
exclude the feedback color/depth targets, CPU request data, geometry, driver
overhead, and the shared font rendering resources.

This is an instructional software paging implementation with one static
directional-light volume. Adaptive screen-footprint selection illustrates the
view-dependent refinement idea in adaptive shadow maps; it does not reproduce
the original paper's shadow-edge error metric or cost/benefit refinement.

Feedback readback stalls the CPU/GPU, and its reduced resolution can miss thin
receivers or request a slightly different mip at triangle boundaries. Each new
page redraws the entire small scene rather than using per-page caster culling.
There are no directional clipmaps, GPU allocation, asynchronous feedback,
temporal mip blending, soft-shadow penumbra estimation, or automatic moving-caster
invalidation. The scene is static; changing the light explicitly clears all
pages. Any future animation must invalidate affected pages or clear the cache.
Mip/fallback transitions and coarse bias can be visible, especially under cache
pressure. The root guarantees a valid depth lookup, not finest-resolution coverage.

`requested` counts non-root pages with feedback, including ancestors; `pending`
counts selected pages still waiting for the render budget or paused streaming.
Requests below the working-set cutoff continue to use fallback. `rendered`
includes an optional root refresh, while `evictions` is cumulative.

## GPU smoke test

```powershell
.\bin\Shadows\Release\Virtual_Shadow_Mapping.exe --smoke-test --capture build/virtual-shadow-map.ppm
```

The hidden-window test renders 95 frames on a real OpenGL context and exits with
nonzero status on shader-link, framebuffer, GL, or paging-invariant failures.
It exercises a settled camera, cache pressure and eviction, camera movement,
light invalidation while paused, root fallback, resumed low-budget streaming, resizing,
and the coarse comparison mode. GPU readback verifies page-table ownership and
that the root depth page contains rendered geometry. The optional binary PPM capture records the
final frame. Without `--smoke-test`, `--capture` saves frame 30 and leaves the
interactive sample running. A display/driver is required even for the hidden test.

## References

- Fernando, Fernandez, Bala, and Greenberg, [Adaptive Shadow Maps, SIGGRAPH 2001](https://www.graphics.cornell.edu/pubs/2001/FFBG01.pdf):
  hierarchical, view-dependent shadow-map refinement within a memory budget.
- Epic Games, [Virtual Shadow Maps](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine):
  demand-driven shadow pages, reuse, and cache invalidation in a production renderer.
- Graphics Programming Discord, [Virtual Shadow Maps](https://graphics-programming.org/blog/virtual-shadow-maps):
  virtual/physical page tables and page rendering background.
- Local [Shadow Mapping](../Shadow_Mapping/) and
  [Virtual Texturing](../../Basics/Texture_VirtualTexturing/) samples provide
  the two-pass depth and bounded physical-cache context for this example.
