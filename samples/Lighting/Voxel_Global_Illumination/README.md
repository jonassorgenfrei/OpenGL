# Voxel-Based Global Illumination

A procedural room demonstrates one diffuse bounce with voxel cone tracing,
including color bleeding from red and blue walls and a warm emissive strip.
Requires **OpenGL 4.3 core**; native macOS OpenGL cannot run this sample.

## Build and run

Configure using the [root README](../../../README.md), then:

```powershell
cmake --build build/windows --config Release --target Voxel_Global_Illumination --parallel 2
.\bin\Lighting\Release\Voxel_Global_Illumination.exe
```

On Linux, launch `bin/Lighting/Voxel_Global_Illumination`.
Optional `--capture image.ppm` saves frame 30 and continues running.

## Controls

| Control | Action |
| --- | --- |
| WASD / Q E | Move / down and up |
| Alt + left / middle / right mouse | Rotate / pan / dolly camera |
| Mouse wheel | Zoom |
| R | Reset camera |
| T | Combined / direct / indirect / cone visibility |
| V | Scene / voxel albedo / voxel radiance |
| F / N | Toggle horizontal radiance slice / cycle its mip |
| [ / ] | Lower / raise slice |
| G | Switch 64 / 128 grid resolution |
| C / L | Toggle neutral wall colors / change light direction |
| Space | Start / stop box movement |
| - / + | Decrease / increase indirect gain |
| H / Esc | Help / exit |

Try **T** and **C** to inspect how wall colors affect indirect light on the
white floor. **V**, **F**, and **N** expose the volume and its filtered mips.

## Rendering

The numbered steps in `main()` allocate the volumes, voxelize axis-aligned
boxes, inject shadowed direct light and emission, generate radiance/opacity
mips, and gather indirect light with five hemisphere cones. Wider cone
footprints sample coarser mips. The volume is reused until geometry, materials,
lighting, or grid resolution changes. Keyboard input is handled in
`processInput()`, with separate mouse, scroll, and resize callbacks as in the
other lighting examples. Camera, shaders, and help use the shared modules.

This example supports procedural boxes and one diffuse bounce. Coarse voxels,
isotropic filtering, and ray offsets can cause light leakage, blocky shadows,
and lost contact detail. Moving geometry rebuilds the whole volume. Texture
storage is approximately **5.29 MiB** at 64 cubed and **42.29 MiB** at 128 cubed.

## References

- [Issue #37 and implementation links](https://github.com/jonassorgenfrei/OpenGL/issues/37)
- Andrew Pham, [Voxel Cone Tracing](https://andrew-pham.blog/2019/07/29/voxel-cone-tracing/)
- Crassin et al., [Interactive Indirect Illumination Using Voxel Cone Tracing](https://research.nvidia.com/publication/2011-09_interactive-indirect-illumination-using-voxel-cone-tracing)
