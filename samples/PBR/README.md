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
