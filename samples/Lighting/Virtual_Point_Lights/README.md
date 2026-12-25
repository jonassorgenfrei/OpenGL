# Virtual Point Lights (Instant Radiosity)

Run the `Virtual_Point_Lights` target with OpenGL 4.1.
This example follows the **Virtual Point Lights (Instant Radiosity)** slide in
chapter 5, *Globale Beleuchtungsphaenomene*.

## What to look for

1. Press **T** for direct light only. The blocks cast dark shadows on the floor.
2. Press **T** again to isolate the first bounce. Look near the red and green
   walls for light that picked up the color of the reflecting surface.
3. Press **L** to see where the particles landed. The white light suspended
   near the ceiling is the primary source.
4. Toggle **Space** and watch the floor beside the blocks. Without VPL shadows,
   reflected light can travel through a block. The primary shadow stays enabled.
5. Press **T** once more to return to the combined view.

Use **Alt + left/middle/right drag** to rotate, pan or dolly, the wheel to zoom,
**R** to reset the camera, **H** for help and **Esc** to exit.

## How it works

- In `src/main.cpp`, `createLights()` traces up to 192 equal-power rays from the source.
  Each first hit stores a position, the surface normal and the reflected intensity.
  Rays that leave through the opening carry their power out of the room.
- The depth pass renders six faces per light into a cubemap array. Each texel
  stores distance divided by the far plane. The scene and source are static,
  so moving the camera never requires rebuilding these maps.
- In `shader/scene.frag`, the emitter cosine restricts each VPL to the outward
  hemisphere. The receiver cosine accounts for the orientation of the lit surface.
  A depth comparison tests visibility before the contributions are added.

Each light needs six shadow layers. On GPUs with fewer layers the sample
reduces the ray count and divides the same power among those rays. A minimum
distance of 0.4 scene units in the inverse-square term limits bright spots.
The shadow pass relies on closed boxes and stores their back faces to reduce
self-shadowing. The example stops after one diffuse bounce.
