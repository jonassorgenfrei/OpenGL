# Voxel-Based Global Illumination

A small diffuse voxel cone tracing example addressing [issue #37](https://github.com/jonassorgenfrei/OpenGL/issues/37).
It follows the virtual shadow mapping sample's layout: sample-local `src/` and
`shader/` files, CMake registration, shared `Camera`, `Shader`, `FileSystem`,
window, input, font, and help modules. Initialization, allocation, numbered
rendering steps, the frame loop, and cleanup appear directly in `main()`.
Only repeated scene drawing, input callbacks, and diagnostics are helpers.

The open room contains red and blue walls, white boxes, and a small warm
emissive strip. All geometry is procedural; no model or texture downloads are
needed. There is no constant ambient term: shadowed surfaces receive indirect
light by sampling the voxelized scene.

## Build and run

Configure with either workflow in the [root README](../../../README.md), then:

```powershell
cmake --build build/windows --config Release --target Voxel_Global_Illumination --parallel 2
.\bin\Lighting\Release\Voxel_Global_Illumination.exe
```

On Linux, build the same target in your configured directory and launch
`bin/Lighting/Voxel_Global_Illumination`. **OpenGL 4.3 core** is required for
compute shaders and image load/store. Native macOS OpenGL stops at 4.1 and
cannot run this example. No vendor extensions or sparse textures are used.

## What to try

1. Press **T** to compare combined lighting, direct only, indirect only, and
   cone visibility. In the indirect-only view, inspect red light on the floor
   near the left wall and warm light below the emissive strip. The direct-only
   view leaves surfaces without direct light dark.
2. Press **C** to neutralize the colored walls. This changes their reflected
   light as well as their visible color. Press **L** to illuminate the other
   side of the room and rebuild the injected radiance.
3. Press **V** to inspect occupied albedo voxels, then injected radiance.
   Empty cells are transparent; occupied cells can be dark if unlit.
4. Press **F** to show the horizontal XZ radiance slice. Move its height with
   **[ / ]** and cycle mip levels with **N**. Coarser levels combine radiance
   and occupancy over larger footprints, as the cones do during gathering.
5. Press **G** to compare 64-cubed and 128-cubed grids. The higher resolution
   reduces blockiness and some leakage, while using eight times the storage.
6. Press **Space** to move the small box. Each change rebuilds the volume,
   including empty cells, so old positions do not leave stale lighting.
   Stop movement and move the camera: the rebuild count stays constant.

| Control | Action |
| --- | --- |
| WASD / Q E | Move / down and up |
| Hold right mouse button | Look around |
| Mouse wheel | Change camera field of view |
| R | Reset camera |
| T | Combined / direct / indirect / cone visibility |
| V | Scene / voxel albedo / voxel radiance |
| F | Show / hide horizontal radiance slice |
| N | Cycle slice mip |
| [ / ] | Lower / raise slice height |
| G | Switch 64 / 128 grid resolution |
| C | Colored / neutral walls |
| L | Switch light direction |
| Space | Start / stop box movement |
| - / + | Decrease / increase indirect gain (default 1) |
| H / Esc | Help / exit |

## Rendering steps

1. **Allocate the volumes.** A fixed ten-unit cube, from `(-5,-1,-5)` to
   `(5,9,5)`, contains the entire scene. Material `RGBA8` stores linear albedo
   and binary occupancy. Normal/emission `RGBA16F` stores a face normal and
   scalar emissive strength. Radiance/opacity `RGBA16F` has a complete mip
   chain. Empty border samples contribute zero.
2. **Voxelize the boxes (`voxelize.comp`).** One compute invocation owns each
   cell. A conservative cell/box overlap test writes solid occupancy, color,
   the nearest face normal, and emission. Last box wins at overlaps. Empty
   cells are overwritten too. Both the rasterized scene and the compute
   uniforms come from the same plain `Box` records in `main()`.
3. **Inject radiance (`inject.comp`).** Occupancy rays toward the directional
   light estimate visibility. Each occupied voxel receives Lambertian outgoing
   radiance `albedo * lightColor * max(N dot L, 0) * visibility / pi`, plus
   emission. Indirect lighting is never fed back into this pass. A texture-fetch
   memory barrier makes voxel writes visible before injection; a texture-update
   barrier makes injected image writes visible before mip generation.
4. **Filter (`glGenerateMipmap`).** Average premultiplied outgoing radiance and
   opacity together. Empty cells contribute `(0,0,0,0)`, preserving fractional
   coverage in coarser levels. The volume is reused until geometry, materials,
   light direction, or grid resolution changes.
5. **Gather (`scene.frag`).** Rasterize the boxes and trace five cones in the
   receiving surface's hemisphere. Cone diameter grows with distance; explicit
   LOD `log2(diameter / voxelWidth)` selects the footprint's mip. Front-to-back
   composition accumulates premultiplied radiance and opacity, stopping at the
   volume boundary or near full opacity. A normal cone weighs 1/3 and four
   tilted cones each weigh 1/6. This coarse cosine-weighted quadrature estimates
   irradiance/pi, so multiplying by receiver albedo yields one diffuse bounce.
   Add shadowed direct light and emission, apply simple tone mapping, then gamma
   encode once. The visibility comparison displays one minus gathered opacity.
6. **Inspect (`debug.frag`).** Ray march the base-level voxel albedo/radiance,
   or sample a horizontal radiance slice at a selected mip. The normal scene
   and voxel views share the camera and volume bounds.

## Memory and scope

At 64 cubed, material storage is **1 MiB**, normal/emission is **2 MiB**, and
radiance including its mip chain is approximately **2.29 MiB**: **5.29 MiB**
total. At 128 cubed these become **8**, **16**, and **18.29 MiB**, approximately
**42.29 MiB** total. These figures exclude geometry, driver overhead, framebuffer
storage, and shared text rendering resources. Mip counts and the shader box
array limit are deliberately small and explicit.

This example uses **analytic solid-box voxelization**, rather than a general
triangle voxelizer. Boxes must be axis-aligned and inside the volume; support
for imported meshes would need a separate voxelization stage. It demonstrates
voxel GI and its data flow without rasterization-axis selection, concurrent
image-write races, or atomic color accumulation.

It approximates **one diffuse bounce**. Five cones and isotropic averaged mips
are coarse: thin occluders, nearby opposing surfaces, coarse mips, and the
normal-based starting offset can produce leakage, over-occlusion, missing
contact detail, or displaced color bleeding. Isotropic voxels do not preserve
the outgoing directional distribution. There are no glossy cones, anisotropic
mips, sparse octrees, clipmaps, temporal filtering, or multiple-bounce feedback.
Direct shadows are also voxel-resolution approximations, not accurate mesh
shadows. Empty space outside the volume has no environment illumination.
Moving geometry rebuilds all cells; this favors clarity over large-scene speed.

## GPU smoke test

```powershell
.\bin\Lighting\Release\Voxel_Global_Illumination.exe --smoke-test --capture build/voxel-gi.ppm
```

The hidden-window test requires a real OpenGL context. It exits nonzero on
shader-link, GL, or validation failure. Fourteen deterministic frames exercise
all lighting modes, voxel views, a filtered slice, neutral wall materials,
light changes, moved geometry, both grid sizes, and resizing. GPU readback
checks occupied/empty cells, finite nonnegative radiance, matching opacity,
the mip chain's mean coverage and light, removal of old geometry, and a changed
light injection. Image readback verifies that indirect light brightens the
combined image and that the indirect-only image contains illumination.
White floor probes verify that changing the wall to neutral removes red color
bleeding, independently of the wall's own visible base color.
The rebuild count verifies reuse when only display settings change.

The optional binary PPM capture records the final frame. Without
`--smoke-test`, `--capture` saves frame 30 and continues running interactively.

## References

- [Issue #37 and its implementation links](https://github.com/jonassorgenfrei/OpenGL/issues/37).
- Andrew Pham, [Voxel Cone Tracing](https://andrew-pham.blog/2019/07/29/voxel-cone-tracing/):
  voxelization, radiance injection, filtering, and cone gathering background.
- Crassin et al., [Interactive Indirect Illumination Using Voxel Cone Tracing](https://research.nvidia.com/publication/2011-09_interactive-indirect-illumination-using-voxel-cone-tracing), 2011.
- Local [SSAO](../SSAO/) and [Diffuse Irradiance](../../PBR/Diffuse_irradiance/)
  samples provide related occlusion and diffuse-light integration context.

This is an independent instructional implementation of the technique. It does
not copy the linked projects' code or reproduce their production feature sets.
