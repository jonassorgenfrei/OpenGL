# Screen-space ambient occlusion

Run the `SSAO` target. It starts with LearnOpenGL hemisphere sampling and blur enabled.
**I** cycles through LearnOpenGL, OGLDev stored positions, and OGLDev depth reconstruction.
The live panel shows current settings. The window is resizable; **F2** toggles fullscreen.

**F** toggles OGLDev's flat-surface fix (enabled by default): normals reconstructed
from positions/depth orient samples into the visible hemisphere, with linear visibility.
With F off, the original full 3D kernel and squared visibility darken flat surfaces.
Use **L** for shared lighting/materials, or **D** to compare the AO buffers directly.

## Controls

| Key | Action |
| --- | --- |
| I | Cycle implementation |
| F2 | Toggle fullscreen; restore previous window bounds |
| Q / E | Adjust LearnOpenGL radius or OGLDev depth range |
| B | Toggle blur |
| A | Cycle lighting with AO / without AO / AO only |
| D | Toggle grayscale AO view |
| L | Toggle shared / tutorial lighting |
| N | Toggle Hammersley sampling (LearnOpenGL extension) |
| F | Toggle OGLDev flat-surface correction / original reference |
| Alt + left / middle / right drag | Orbit / pan / dolly |
| Mouse wheel | Zoom |
| H | Show keyboard help |
| Esc | Exit |

## References

- [LearnOpenGL SSAO](https://learnopengl.com/Advanced-Lighting/SSAO)
- [OGLDev SSAO](https://ogldev.org/www/tutorial45/tutorial45.html)
- [OGLDev depth reconstruction](https://ogldev.org/www/tutorial46/tutorial46.html)
