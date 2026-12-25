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
| T | Combined / direct / indirect / cone visibility / specular |
| , / . | Decrease / increase specular roughness |
| V | Scene / voxel opacity and albedo / emissive voxel view |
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

The three passes follow lecture 05, *Strahlen-basierte Beleuchtung*.

1. **Voxel Opacity Model** — `voxelize.comp` tests each cell against the room's
   boxes and records opacity, albedo, the closest surface point and emission.
   Press **Space** to move a box and rebuild the grid. Moving the camera reuses it.
2. **Emissive Voxel View** — `rsm.frag` renders depth and diffuse reflected
   radiance from the light. `inject.comp` transfers light to visible voxels
   and adds self-emission. **L** updates lighting while reusing the opacity grid.
   The depth bias follows the surface slope to reduce self-shadowing.
3. **Cone Tracing** — `scene.frag` samples progressively coarser mip levels as
   each cone widens. Accumulated opacity attenuates more distant contributions.
   Five cones cover the hemisphere for diffuse lighting. In the specular view,
   one cone follows the reflection direction. Press **.** to widen it.

Direct lighting has zero indirect bounces. Gathering directly lit voxels
adds one bounce. Additional bounces would require updating the volume again.

The sample uses a dense 3D texture and axis-aligned boxes. It rebuilds the
whole grid for moving geometry. Coarse voxels and isotropic mip filtering
can cause light leaks, blurred reflections and loss of contact detail.

## References

- [Issue #37 and implementation links](https://github.com/jonassorgenfrei/OpenGL/issues/37)
- Andrew Pham, [Voxel Cone Tracing](https://andrew-pham.blog/2019/07/29/voxel-cone-tracing/)
- Crassin et al., [Interactive Indirect Illumination Using Voxel Cone Tracing](https://research.nvidia.com/publication/2011-09_interactive-indirect-illumination-using-voxel-cone-tracing)
