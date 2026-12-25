# Reflective Shadow Mapping

An OpenGL 3.3 sample demonstrating one diffuse light bounce. A directional
shadow map stores depth, world position, normal, and reflected flux. The camera
pass gathers these texels as virtual lights, adding color bleeding and shadow
fill to a procedural scene of colored walls and neutral boxes.

## Build and run

Configure using the [root README](../../../README.md), then:

```powershell
cmake --build build/windows --config Release --target Reflective_Shadow_Mapping --parallel 2
.\bin\Shadows\Release\Reflective_Shadow_Mapping.exe
```

On Linux/macOS, launch `bin/Shadows/Reflective_Shadow_Mapping`.

## Controls

| Key | Action |
| --- | --- |
| Alt + left mouse | Orbit camera |
| Alt + middle mouse | Pan camera |
| Alt + right mouse | Dolly camera |
| Mouse wheel | Zoom camera |
| F2 | Switch to fullscreen |
| R | Reset camera |
| T | Combined / direct only / indirect only |
| Space | Toggle direct shadows |
| N | Gather samples: 16 / 64 / 128 |
| M | RSM resolution: 128 / 256 / 512 |
| [ / ] | Decrease / increase gather radius |
| - / = | Decrease / increase indirect gain |
| L | Switch light direction |
| F / V | Toggle panel / cycle overview and individual RSM buffers |
| H / Esc | Help / exit |

## Lecture 05 walkthrough

1. Inspect the four views in the default panel. The light pass writes depth
   and three color attachments simultaneously using multiple render targets
   (MRT). Press **V** to enlarge each view. Nearer depths appear brighter.
   Position and normal are remapped to RGB for display. The flux preview
   divides out projected texel area so its colors stay comparable across resolutions.
2. Press **T** once for direct light and again for the diffuse bounce alone.
   Look for the green tint on the right box and light in the tall box's shadow.
   In `shader/scene.frag`, `gatherIndirect` uses the world positions to find
   the distance and direction between a light-visible texel and the receiver.
   Both normals must face the connecting segment for a contribution.
3. Press **N** to compare sample counts. Sampling radius uniformly places
   more samples per unit area near the receiver's projection. The shader
   weights each sample by twice its normalized radius to compensate.
   Press **L** to see how changing the light changes the available emitters.

## Rendering

1. Render a separate 4096 x 4096 direct-shadow depth map (capped by the GPU limit),
   and a smaller RSM containing depth, position, normal, and flux.
2. Shade the camera view with filtered PCF shadows and a rotated disk of RSM lights,
   using radial importance sampling to favor nearby emitters.
3. Filter the scrambled, spatially stratified indirect samples using positions
   and normals to preserve edges, then combine with direct light, tone-map, and
   draw the selected debug buffer.

Flux is scaled by projected texel area; the gather weight compensates for
texture resolution and sample count. Changing resolution therefore preserves
approximate brightness. Empty and out-of-map samples contribute zero.

Only light-visible surfaces contribute, and the finite gather radius limits
transport. Secondary visibility is omitted, so indirect light can leak through
objects. Low sample counts can still show noise; a 0.3-unit falloff clamp softens
contact bounce. Gathering and spatial filtering run at full camera resolution.

Reference: Dachsbacher and Stamminger, [Reflective Shadow Maps, I3D 2005](https://doi.org/10.1145/1053427.1053460).
