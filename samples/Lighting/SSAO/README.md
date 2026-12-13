# Screen-space ambient occlusion

Demonstrates screen-space ambient occlusion, including the depth reconstruction described in
[OGLDev tutorial 46](https://ogldev.org/www/tutorial46/tutorial46.html).
Run the `SSAO` target. The window title identifies the active implementation.
Startup uses LearnOpenGL's standard 64-sample hemisphere, radius 0.5, bias 0.025,
blur enabled, and its original point-light composition. Hammersley sampling and
shared lighting start disabled. The OGLDev variants remain available through I
as reference comparisons.
The live settings panel shows the current implementation, active Q/E value,
saved value for the other method, blur, AO display, sampling mode, camera FOV,
sample count, bias, visibility power, and lighting setup. It stays visible with
keyboard help closed; changes appear immediately.
The window can be resized. **F2** toggles fullscreen on the monitor containing
most of the window, then restores its saved windowed position and size. The
panel shows the current mode and framebuffer resolution.

Geometry/depth, AO, and blur targets follow the framebuffer's pixel dimensions,
including high-DPI sizes. Viewport, projection aspect ratio, reconstruction rays,
noise tiling, and screen-space lighting coordinates update with those targets.
Zero-size minimized framebuffers pause rendering and allocation until restored.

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
| LearnOpenGL (default) | RGB32F position, RGB16F normal, RGB8 albedo, Depth32F | Deferred point light |
| OGLDev position buffer | RGB32F position, Depth32F | Forward directional light plus AO |
| OGLDev depth reconstruction | Depth32F only | Forward directional light plus AO |

Switching releases the previous geometry attachments and allocates only the
textures required by the new mode. Both OGLDev modes use the same signed 3D kernel,
depth-range threshold, lighting, and optional blur so their outputs can be compared.
Their geometry storage is 16 versus 4 bytes per pixel (before driver padding).
The AO and optional blur targets are separate R16F textures shared by all modes.
LearnOpenGL intentionally retains its different hemisphere sampling and lighting.

### Comparing the visible result

**L** switches between the original tutorial lighting (the default) and shared
directional lighting with a constant 0.95 albedo. Shared lighting applies the
same ambient/diffuse/specular intensities (0.30/0.50/0.10) to every implementation.
With **A** set to lighting without AO, switching **I** should then leave the scene
unchanged. Enable AO again to compare only the occlusion contribution. **D**
shows the AO buffer directly, independently of lighting and materials.

The tutorial lighting modes differ substantially: LearnOpenGL uses a blue point
light and constant albedo; OGLDev uses a directional light and textured materials.
Switching those setups together with the AO implementation is not an isolated
AO comparison. Shared lighting removes that additional source of variation.

The AO estimators themselves also produce different brightness. LearnOpenGL's
normal-oriented hemisphere leaves an isolated flat wall fully visible. OGLDev's
signed 3D kernel counts samples behind that same surface as occluded, then squares
visibility. The fixed kernel, hard range cutoff, lack of per-pixel rotation, and
visibility power 2 all affect its appearance. Q/E adjusts different quantities:
LearnOpenGL's spatial radius and OGLDev's depth-range threshold cannot be equated
by setting them to the same numeric value.

This is a limitation of the OGLDev reference estimator. An isolated plane should
have full ambient visibility on its exposed side. Counting the plane's own
interior produces an unwanted dark baseline, so matching the reference shader
does not make that baseline physically correct. A corner can reduce visibility
further, but much of the apparent effect is already present on open flat areas.
With approximately half the samples counted as occluded, the reference's square
leaves about 25% of the ambient term; diffuse and specular light are unaffected.
The [LearnOpenGL discussion](https://learnopengl.com/Advanced-Lighting/SSAO)
describes this gray-wall problem and uses a normal-oriented hemisphere to avoid
counting the underlying surface. The two OGLDev paths agree with each other and
the reference in the controlled checks, so the dark baseline is not evidence of
a remaining depth-reconstruction error.

An actual-scene check at 1280x720, 45-degree FOV, LearnOpenGL radius 0.5, OGLDev
depth range 1.5, and blur enabled measured the following in a flat-wall region:

| AO implementation | Mean wall visibility | Mean corner visibility | Mean visibility over the scene |
| --- | --- | --- | --- |
| LearnOpenGL hemisphere | 1.000000 | 0.919076 | 0.991036 |
| OGLDev stored position | 0.287728 | 0.155672 | 0.276403 |
| OGLDev depth reconstruction | 0.287728 | 0.155672 | 0.276414 |

The wall region uses x=40%-60%, y=88%-94% of the AO texture with a bottom-left
origin. These scene-specific values explain the brightness difference; they
are not universal AO targets. The corner region uses x=45%-55%, y=84%-86%.
OGLDev does detect extra corner occlusion (0.288 down to 0.156), but its unwanted
dark baseline on open walls dominates much of the image. These measurements
establish reference behavior and local contrast, not physical AO accuracy.
The two OGLDev paths differed by at most 0.000125389
in mean AO over the checked images. With shared lighting and AO disabled, all
three scene images matched exactly outside the live settings panel.

## Comparison with LearnOpenGL

The standard path follows the [LearnOpenGL SSAO chapter](https://learnopengl.com/Advanced-Lighting/SSAO)
and its [example implementation](https://github.com/JoeyDeVries/LearnOpenGL/tree/a545a703f95893258d16dbe32f5ccbb6400fd213/src/5.advanced_lighting/9.ssao).
The comparison uses identical input textures and uploaded kernels, rather than
expecting the different scenes and random sequences to produce identical images.

| Stage | Reference behavior retained here |
| --- | --- |
| Geometry | View-space position, normalized inverse-transpose view/model normals, inverted room normals, constant albedo 0.95 |
| Kernel | 64 normalized positive-Z hemisphere directions, random radial length, then `0.1 + 0.9 * (i/64)^2` weighting |
| Rotation | Repeating 4x4 XY noise, nearest filtering, Gram-Schmidt tangent and a normal-oriented TBN basis |
| AO | Radius 0.5 scales offsets, bias 0.025, `sampleDepth >= samplePos.z + bias`, smooth depth-range weighting, visibility `1 - occlusion/N` |
| Blur | 16 taps at integer offsets -2 through 1 in each direction |
| Lighting | AO modulates `0.3 * albedo` ambient only; Blinn-Phong exponent 8 and attenuation coefficients 0.09 and 0.032 |

The noise tiling scale is calculated from texture sizes instead of the example's
hardcoded 800x600 screen size. Position storage is RGB32F rather than RGBA16F,
normal storage is RGB16F, and AO storage is explicitly R16F. These preserve the
required data while changing storage precision. The shared AO textures use linear
filtering for OGLDev's blur; LearnOpenGL's integer-offset taps still sample texel
centers. This sample clamps blur textures at the screen boundary. Blur is
optional through B here; the reference applies it every frame.

Background and zero radius return full visibility. Projected samples outside the
screen or behind the camera are excluded from both the AO sum and its divisor;
in the valid interior the divisor remains 64. These are explicit boundary guards
beyond the reference shader, which relies on texture clamping.

**N** enables a local extension, not part of LearnOpenGL's example: cosine-weighted
Hammersley directions on a unit hemisphere around positive Z. They use the same
TBN, radius, bias, and range check, but do not use the standard kernel's random
radial lengths and near-origin weighting. The standard reference comparison runs
with this extension disabled.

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
| F2 | Toggle fullscreen / windowed, restoring the previous window position and size |
| I | Cycle implementation; shown in window title and console |
| L | Toggle shared lighting/materials versus the original tutorial setups |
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
a mean error of 0.75 in these tests. The scene check passed 135 frames and 42 AO
captures with no failures or OpenGL errors; the largest mean difference between
the two local OGLDev modes was 0.000152941. On the room/nanosuit scene, the adapted
and upstream depth shaders also matched exactly in the tested interior region.

The LearnOpenGL comparison is retained in `build/learnopengl-reference/`. It uses
the unmodified upstream shaders and their 800x600 noise-tiling dimensions. All 33
comparisons passed with zero mean error: AO on three depth configurations at
three fields of view, blur, point-light composition, and all three geometry
attachments under nonuniform scaling with both normal orientations. It also
checks that disabling AO changes only ambient lighting, zero radius and
background return full visibility, and invalid screen-edge samples are excluded
from the divisor. In the controlled edge case visibility was corrected from 0.5
to 0, consistent with every valid sample being occluded.
The latest scene run also exercised the local Hammersley option.

The settings/comparison harness in `build/ssao-comparison/` passed 33 frames,
checking shared lighting equivalence, both AO buffers, L press/hold/release,
Q/E parameter independence, blur, Hammersley sampling, debug and display modes,
camera FOV, and keyboard help with the live panel visible. Captured frames were
also inspected for panel legibility and help overlap. The original help API
remains available to samples that do not supply settings rows.

The resize harness in `build/ssao-resize/` passed 42 rendered frames, three
zero-size minimized waits, and six fullscreen/windowed monitor requests across
all three implementations. It checks framebuffer completeness and texture sizes,
viewport, projection/reconstruction aspect ratios, screen-size uniforms, resource
release, bounded AO output, F2 press/hold behavior, and restoration of saved window
bounds. Resize requests include 800x600, 641x479, 512x896, 1600x900, 320x180, 1x1,
and the monitor's native mode, using the actual size returned by GLFW. Fullscreen
monitor requests are intercepted while resizing a real hidden window, so the
automated check does not take over the desktop display. Captures at narrow and
portrait sizes were inspected for settings-panel layout.
