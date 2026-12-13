# Screen-space ambient occlusion

Implements [issue #16](https://github.com/jonassorgenfrei/OpenGL/issues/16),
including the depth reconstruction described in
[OGLDev tutorial 46](https://ogldev.org/www/tutorial46/tutorial46.html).
Run the `SSAO` target. The window title identifies the active implementation.

## Initial analysis

The original sample contained two pipelines selected by `LEARNOPENGL` at compile
time. LearnOpenGL was enabled and already provided a position/normal/albedo
G-buffer, hemisphere sampling, optional Hammersley sampling, blur, and deferred
lighting. The alternate OGLDev path stored view-space positions, sampled a sphere,
and applied the AO texture during a second geometry rendering pass. Both paths
shared the room, nanosuit, camera, fullscreen quad, and input handling.

The `OGLDEPTHBUFFEROPT` branch only threw `Not Implemented`. Completing tutorial 46
required a sampleable depth attachment, a depth-only geometry pass, and view-space
position reconstruction. The existing OGLDev shader mixed visibility and
occlusion conventions, used the radius only as a depth-range cutoff without
scaling the kernel, and carried over OGLDev's depth comparison direction without
adapting it explicitly to GLM's right-handed camera. AO debug output blitted a
red-only texture directly to the screen.

## Runtime comparison

Press **I** to cycle between these implementations without rebuilding:

| Implementation | Geometry textures | Lighting |
| --- | --- | --- |
| LearnOpenGL | RGB32F position, RGB16F normal, RGB8 albedo, Depth32F | Deferred point light |
| OGLDev position buffer | RGB32F position, Depth32F | Forward directional light plus AO |
| OGLDev depth reconstruction (default) | Depth32F only | Forward directional light plus AO |

Switching releases the previous geometry attachments and allocates only the
textures required by the new mode. Both OGLDev modes use the same sphere kernel,
radius, bias, lighting, and optional blur so their outputs can be compared.
Their geometry storage is 16 versus 4 bytes per pixel (before driver padding).
The AO and optional blur targets are separate R16F textures shared by all modes.
LearnOpenGL intentionally retains its different hemisphere sampling and lighting.

All modes render geometry, estimate AO, optionally blur it, and display either the
lit scene or the AO texture. AO affects ambient lighting only. Screen samples
outside the viewport, behind the camera, or on cleared background are ignored;
zero radius produces full visibility. The AO display copies the red channel to
RGB to show grayscale.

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
| Q / E | Decrease / increase radius; zero disables occlusion |
| Alt + left / middle / right drag | Orbit / pan / dolly camera |
| Mouse wheel | Zoom |
| H | Show keyboard help |
| Esc | Exit |

## Validation

Build with `cmake --build <build-directory> --config Release --target SSAO`.
Check all three implementations, switch repeatedly, compare the two OGLDev AO
views at the same camera and radius, and exercise blur, lighting comparison,
Hammersley sampling, zero radius, and zoom. OGLDev position and depth modes should
agree closely, allowing for floating-point reconstruction at depth boundaries.
Empty background should remain white in AO view, and debug output should be gray.

Validated on Windows with an MSVC Release build and a temporary integration
harness running the actual sample in a hidden GLFW window: 216 frames, 60 AO
readbacks, no failures or OpenGL errors. The run checked repeated I-key presses,
holds and releases, attachment allocation and release, three fields of view,
three radii (including zero), both blur settings, empty background, Hammersley
sampling, grayscale output, and A-key lighting comparison in all modes.
The largest mean absolute difference between the two OGLDev AO outputs was
0.000179917 on a 0–1 scale. The harness and readback images are in the worktree's
ignored `build/` directory.
