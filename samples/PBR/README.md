# PBR Examples

Each example is a separate executable with its own source and shader files.

## [Lighting](Lighting/)

Introduces physically based shading with metallic and roughness material parameters.
The fragment shaders calculate direct lighting using a microfacet BRDF.
An untextured mode varies material parameters across a grid of spheres.
A textured mode reads albedo, normal, metallic, roughness, and ambient-occlusion maps.
The SHADED_STATE and TEXTURE definitions select the rendering mode and material set.
The example makes it possible to compare material response under the same point lights.

## [Diffuse irradiance](Diffuse_irradiance/)

Adds diffuse image-based lighting to the physically based sphere scene.
An HDR equirectangular image is first converted into an environment cubemap.
A convolution pass integrates incoming light and stores the result in an irradiance cubemap.
The PBR shader samples that irradiance using the surface normal for its diffuse ambient contribution.
A background pass displays the environment; I switches between the environment and irradiance map.
Keys 1, 2, and 3 select Newport loft, Empty workshop, and Thatch chapel; N cycles through them.
The background and diffuse lighting switch together using precomputed maps.
The window title identifies the current HDRI and background mode; H shows the controls.

## [Spherical Harmonics](Spherical_Harmonics/)

Press 0 to see the original HDRI and 1 through 9 to reconstruct it with that many bands.
Press M to switch the sphere between a rough gray surface (default) and a perfect mirror.
At level 0, compare the sharp window reflections in the mirror with the broad highlights
on the rough surface. Then add SH bands and watch how much detail returns in the mirror.
Hold Left or Right to rotate the dome. R resets the angle, S hides or shows the sphere,
N cycles through the loft, chapel and workshop, and H shows the controls.

The CPU projects linear red, green and blue radiance separately onto the real spherical
harmonics. Each texel contributes in proportion to the solid angle it covers.
Band l adds 2l + 1 orders, so N bands (l = 0 through N - 1) need N squared RGB coefficients.
The overlay compares packed RGB32F coefficients (12 bytes each) with the RGB16F base image
(6 bytes per texel). The storage ratio divides the original image size by the selected size.
Level 0 saves 0%. Nine bands reduce the loft from 7,680,000 bytes to 972 bytes,
a ratio of about 7,901:1 (99.9873% saved). These figures exclude mipmaps,
temporary buffers and driver padding.

| Bands | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| RGB coefficients | 1 | 4 | 9 | 16 | 25 | 36 | 49 | 64 | 81 |
| Bytes | 12 | 48 | 108 | 192 | 300 | 432 | 588 | 768 | 972 |

The mirror samples radiance along the reflection vector. The rough coating approximates
a broad reflection by centering a cosine lobe on that same vector. For diffuse lighting
it evaluates the same sum along the surface normal with a cosine convolution weight per band.
At level 0 a separate pass integrates a downsampled HDRI for the diffuse reference.
Try W to disable smoothing and compare levels 3 and 9. The diffuse lighting changes less
than the reflection because cosine weighting suppresses high frequencies.
Bright windows can cause ringing in the raw sum. Smoothing tapers the higher bands
to reduce those rings at the cost of some detail.

## [Specular IBL](Specular_IBL/)

Extends image-based lighting with a specular environment contribution using the split-sum approximation.
The setup converts an HDR image into a cubemap and computes diffuse irradiance.
A prefilter pass stores environment reflections for different roughness levels in cubemap mip levels.
A separate integration pass generates a two-channel BRDF lookup texture.
The PBR shaders combine these textures with material parameters and direct lighting.
Keys 1, 2, and 3 select the same HDRIs as the diffuse sample; N cycles through them.
Each selection switches the environment, irradiance, and prefiltered reflection maps together.
The BRDF lookup texture is computed once and shared across environments.
The former RENDER_* macros are runtime controls: M toggles textured materials and the sphere grid,
B toggles the BRDF lookup view, and I cycles the environment, irradiance, and prefilter backgrounds.
The [ and ] keys adjust the prefilter background mip level in steps of 0.2, clamped to 0 through 4.
Defaults remain textured materials, no BRDF view, and a prefilter background at mip level 1.2.
The window title shows the selected options; H shows the controls.
