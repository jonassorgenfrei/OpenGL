# Horizon-based ambient occlusion

Run the `HBAO` target. It starts with half-resolution HBAO and blur enabled.
**I** switches between HBAO and HBAO+ in the same room as the SSAO example.
The live panel shows the current settings. **H** opens keyboard help.

## Controls

| Key | Action |
| --- | --- |
| I | Switch HBAO / HBAO+ |
| F2 | Toggle fullscreen and restore previous window bounds |
| Q / E | Decrease / increase the view-space radius |
| R | Toggle half / full resolution (HBAO) |
| J | Toggle direction jitter (HBAO) |
| F | Toggle the 5 degree bias angle |
| W | Toggle distance weighting |
| B | Toggle depth-aware blur |
| A | Cycle lighting with AO / without AO / AO only |
| D | Toggle grayscale AO view |
| Alt + left / middle / right drag | Orbit / pan / dolly |
| Mouse wheel | Zoom |
| H | Show keyboard help |
| Esc | Exit |

## Lecture examples

Press **D** and turn off blur with **B**. White pixels receive all ambient light.
Look at the floor near the nanosuit and where the walls meet.

- **Horizon search** (`hbao.frag`). Follow one direction outwards in the depth
  buffer. The triangle tangent sets the initial horizon. Only samples that
  raise it add occlusion. Toggle **J** to see how rotating the search directions
  breaks up bands. Use **R** to compare fine detail at the silhouette.
- **Bias and depth discontinuities**. Toggle **F** on shallow slopes to see
  how bias suppresses self-occlusion. Increase the radius with **E** and toggle
  **W** to see why a distant blocker should contribute less than a nearby one.
- **Interleaved rendering**. Press **I**. Follow `hbao_deinterleave.frag`,
  `hbao_plus.frag` and `hbao_reinterleave.frag` in order. Each of the 16 tiles
  holds one offset from every 4 x 4 block. Fixed directions keep neighboring
  reads together within a tile. Reassembling the tiles gives one visibility
  value per screen pixel. Press **B** to filter it while preserving depth edges.

The HBAO+ path is a teaching implementation in OpenGL 3.3. It uses a simplified
normal-based estimator and spatial filtering. It does not use the NVIDIA SDK
or temporal reprojection.

## References

- Bavoil and Sainz, *Image-Space Horizon-Based Ambient Occlusion*, SIGGRAPH 2008
- Bavoil and Jansen, *Particle Shadows and Cache-Efficient Post-Processing*, GDC 2013
- [NVIDIA HBAO+](https://github.com/NVIDIAGameWorks/HBAOPlus)
