# Interior Mapping

Run the `Interior_Mapping` target. Press **I** to see the flat facade and
rotate it with **Left / Right**. Press **I** again at the same angle.
Watch the side walls come into view as you hold **E** to deepen the rooms.

The facade consists of two triangles. For each window, the fragment shader
traces the view ray in tangent space from the glass to the first surface
of a virtual box. The hit point gives the texture coordinates on that surface.
The window cell selects the furnishings from a wall atlas, so each room
keeps its appearance as the camera moves.

## Controls

| Key | Action |
| --- | --- |
| I | Toggle interior mapping / flat facade |
| Left / Right | Rotate the facade |
| Q / E | Decrease / increase room depth |
| W A S D | Move the camera |
| Mouse / wheel | Look around / zoom |
| F2 | Switch to fullscreen |
| H | Show keyboard help |
| Esc | Exit |

## References

- [Colin Leung (NiloCat) - Interior Mapping shader](https://www.youtube.com/watch?v=9zq3mcFcofk)
