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
| WASD / Q E | Move / down and up |
| Hold right mouse / wheel | Look around / zoom |
| R | Reset camera |
| T | Combined / direct only / indirect only |
| Space | Toggle direct shadows |
| N | Gather samples: 16 / 64 / 128 |
| M | RSM resolution: 128 / 256 / 512 |
| [ / ] | Decrease / increase gather radius |
| - / = | Decrease / increase indirect gain |
| L | Switch light direction |
| F / V | Toggle debug panel / cycle RSM buffers |
| H / Esc | Help / exit |

## Rendering

1. Render the scene from the light into depth, position, normal, and flux textures.
2. Shade the camera view with PCF direct shadows and a disk of sampled RSM lights.
3. Apply emitter/receiver cosine factors, inverse-square falloff, and diffuse
   reflectance, then tone-map the result and draw the selected debug buffer.

Flux is scaled by projected texel area; the gather weight compensates for
texture resolution and sample count. Changing resolution therefore preserves
approximate brightness. Empty and out-of-map samples contribute zero.

Only light-visible surfaces contribute, and the finite gather radius limits
transport. Secondary visibility is omitted, so indirect light can leak through
objects. Low sample counts can show patterns; a 0.3-unit falloff clamp softens
contact bounce. Gathering runs at full camera resolution each frame.

Reference: Dachsbacher and Stamminger, [Reflective Shadow Maps, I3D 2005](https://doi.org/10.1145/1053427.1053460).
