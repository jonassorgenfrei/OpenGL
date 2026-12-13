# Screen-space ambient occlusion

Demonstrates screen-space ambient occlusion, including the depth reconstruction described in
[OGLDev tutorial 46](https://ogldev.org/www/tutorial46/tutorial46.html).
Run the `SSAO` target. The window title identifies the active implementation.

## Initial analysis

The original sample contained two pipelines selected by `LEARNOPENGL` at compile
time. LearnOpenGL was enabled and already provided a position/normal/albedo
G-buffer, hemisphere sampling, optional Hammersley sampling, blur, and deferred
lighting. The alternate OGLDev path stored view-space positions, used a signed 3D kernel,
and applied the AO texture during a second geometry rendering pass. Both paths
shared the room, nanosuit, camera, fullscreen quad, and input handling.

The `OGLDEPTHBUFFEROPT` branch only threw `Not Implemented`. Completing tutorial 46
required a sampleable depth attachment, a depth-only geometry pass, and view-space
position reconstruction. The existing OGLDev shader averaged the positive-Z
depth comparison directly. In GLM's negative-Z view space that counts visible
samples, but its rejected samples contributed zero visibility. The current
shader explicitly counts occluded samples, then complements the result.
Using the radius only as a depth-range cutoff is intentional in OGLDev, not an
error. AO debug output blitted a red-only texture directly to the screen.

## Runtime comparison

Press **I** to cycle between these implementations without rebuilding:

| Implementation | Geometry textures | Lighting |
| --- | --- | --- |
| LearnOpenGL | RGB32F position, RGB16F normal, RGB8 albedo, Depth32F | Deferred point light |
| OGLDev position buffer | RGB32F position, Depth32F | Forward directional light plus AO |
| OGLDev depth reconstruction (default) | Depth32F only | Forward directional light plus AO |

Switching releases the previous geometry attachments and allocates only the
textures required by the new mode. Both OGLDev modes use the same signed 3D kernel,
depth-range threshold, lighting, and optional blur so their outputs can be compared.
Their geometry storage is 16 versus 4 bytes per pixel (before driver padding).
The AO and optional blur targets are separate R16F textures shared by all modes.
LearnOpenGL intentionally retains its different hemisphere sampling and lighting.

## Comparison with OGLDev

The reference is [tutorial 45](https://ogldev.org/www/tutorial45/tutorial45.html),
[tutorial 46](https://ogldev.org/www/tutorial46/tutorial46.html), and the upstream
[shader](https://github.com/emeiri/ogldev/blob/ef31cc10c979dcb3235afbad26b6be34b6654877/tutorial46/shaders/ssao.fs)
and [kernel generator](https://github.com/emeiri/ogldev/blob/ef31cc10c979dcb3235afbad26b6be34b6654877/tutorial46/ssao_technique.cpp).

| Detail | OGLDev reference | This sample's OGLDev modes |
| --- | --- | --- |
| Kernel | 64 unnormalized offsets, components in [-1,1], weighted by `0.1 + 0.9 * (i/64)^2` | Same distribution and weighting; a different random sequence |
| Spatial sample | `Pos + gKernel[i]` | Same; no multiplication by the depth-range threshold |
| `gSampleRad` | Accepts the depth comparison only when `abs(Pos.z - sampleDepth) < gSampleRad`; default 1.5 | Same; Q/E adjusts the threshold independently of LearnOpenGL's radius |
| Depth comparison | `step(sampleDepth, samplePos.z)` with positive view Z | `step(samplePos.z, sampleDepth)` with negative view Z; no added bias |
| Output | Square of `1 - occludedSamples/64` | Same in the interior; divide by valid projected samples at screen edges |
| Blur | 4x4 box, half-texel offsets, linear filtering | Same offsets and linear filtering of AO textures |

The tutorial 45 page lists 128 samples; tutorial 46 and both Git shaders use 64.
The count and divisor must agree; this sample uses 64 throughout.

There is a projection inconsistency in the upstream manual
[projection builder](https://github.com/emeiri/ogldev/blob/ef31cc10c979dcb3235afbad26b6be34b6654877/Common/math_3d.cpp):
its `P00 = 1/tan(FOV/2)` describes a horizontal FOV, while tutorial 46's view-ray
formula assumes a vertical FOV. This sample uses GLM's vertical FOV consistently,
so `viewRay = ndc.xy / vec2(P00, P11)` equals the aspect/FOV expression below.

The remaining deliberate differences are this sample's scene and lighting,
nearest filtering of geometry/depth textures to avoid interpolation across
surface boundaries, R16F rather than R32F AO output, and explicit handling of
background, out-of-screen samples, and samples behind the camera. Off-screen and
behind-camera samples are excluded from both the AO sum and its divisor; dividing
by 64 after skipping those samples would introduce a bright border.

A fixed, unnormalized kernel also means an isolated flat wall can have gray AO:
roughly half the samples lie inside the surface, and squaring the remaining
visibility yields about 0.25. Binary depth/range tests with the same finite kernel
at every pixel produce visible bands and repeated silhouettes. The 4x4 blur only
softens them. These artifacts also occur with the upstream shader on this scene;
the LearnOpenGL normal-oriented hemisphere and rotation noise give a cleaner
comparison. This reference mode preserves the OGLDev estimator's behavior.

All modes render geometry, estimate AO, optionally blur it, and display either the
lit scene or the AO texture. AO affects ambient lighting only. Screen samples
outside the viewport, behind the camera, or on cleared background are ignored;
zero radius or depth-range threshold produces full visibility. The AO display
copies the red channel to RGB to show grayscale.

## Depth reconstruction

The depth-only pass uses `oglGPass.vert` with the empty `oglDepth.frag`; its FBO has
no color attachments and sets both draw and read buffers to `GL_NONE`.
`oglssao.vert` interpolates a view ray from the current aspect ratio and tangent
of half the vertical field of view. `oglssao.frag` reconstructs negative view-space
Z from the depth texture, then recovers X and Y from the ray.

With GLM's right-handed projection and column-major indexing:

```glsl
float ndcZ = depth * 2.0 - 1.0;
float viewZ = -projection[3][2] / (ndcZ + projection[2][2]);
vec3 position = vec3(viewRay * -viewZ, viewZ);
```

This adapts tutorial 46 to this sample's convention, where clip W equals minus
view Z. A closer surface has a larger (less negative) view Z. The current
projection and field of view are uploaded every frame, including after zooming.
`gBuffer.h` owns framebuffer allocation and release; `main.cpp` selects geometry,
AO, blur, and lighting programs at runtime.

## Controls

| Key | Action |
| --- | --- |
| I | Cycle implementation; shown in window title and console |
| A | Cycle lighting with AO, lighting without AO, AO only |
| B | Toggle blur |
| D | Toggle grayscale AO debug view |
| N | Toggle Hammersley sampling in LearnOpenGL mode |
| Q / E | Adjust LearnOpenGL radius (default 0.5) or OGLDev depth range (default 1.5); zero disables occlusion |
| Alt + left / middle / right drag | Orbit / pan / dolly camera |
| Mouse wheel | Zoom |
| H | Show keyboard help |
| Esc | Exit |

## Validation

Build with `cmake --build <build-directory> --config Release --target SSAO`.
Check all three implementations, switch repeatedly, compare the two OGLDev AO
views at the same camera and depth-range threshold, and exercise blur, lighting
comparison, Hammersley sampling, zero radius/depth range, and zoom. OGLDev position
and depth modes should agree closely, allowing for floating-point reconstruction
at depth boundaries.
Empty background should remain white in AO view, and debug output should be gray.

Validation uses an MSVC Release build and temporary GPU harnesses in the ignored
`build/ssao-reference/` directory. The reference check runs the unmodified upstream
shaders with an equivalent positive-Z projection and mirrored kernel Z, while
the adapted shaders use GLM's negative-Z projection. It checks flat and sloping
planes, depth discontinuities, small signed offsets, and screen-edge sample
rejection across three fields of view, two aspect ratios, and five depth ranges.
This compares against upstream independently of the two local modes sharing a
shader. A separate harness runs the actual sample, switches implementations,
captures AO, and checks blur, zero radius/depth range, background, grayscale
output, and lighting. Logs and captured images are retained with the harnesses.

The reference check passed 300 comparisons with zero mean error in the tested
regions, including the controlled screen-edge case. The previous shader reached
a mean error of 0.75 in these tests. The scene check passed 126 frames and 39 AO
captures with no failures or OpenGL errors; the largest mean difference between
the two local OGLDev modes was 0.000152941. On the room/nanosuit scene, the adapted
and upstream depth shaders also matched exactly in the tested interior region.
