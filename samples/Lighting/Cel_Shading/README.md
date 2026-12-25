# Cel Shading (Toon Shading)

Run the `Cel_Shading` target. Press **C** and **O** to start with smooth shading
and no outline. Rotate the bunny with the arrow keys to see how the light falls
on its surface. Then add the two steps from the lecture back one at a time.

1. **Color set (C)**. The fragment shader uses the cosine between the normal
   and the light direction as a lookup coordinate. Negative values map to zero.
   With nearest filtering, each quarter of the range selects one of four colors.
   Switch to linear filtering to see the same colors blend into one another.
2. **Outline (O)**. The vertex shader pushes the vertices out along their normals.
   Culling front faces leaves the inside of this enlarged shell visible.
   The original surface hides most of it through depth testing. Look for the
   black rim around the ears. This method outlines silhouettes and does not
   trace every boundary between color bands.

## Controls

| Key | Action |
| --- | --- |
| C | Toggle discrete / interpolated colors |
| O | Toggle the outline |
| Left / Right | Rotate the bunny |
| W A S D | Move the camera |
| Mouse / wheel | Look around / zoom |
| F2 | Switch to fullscreen |
| H | Show keyboard help |
| Esc | Exit |

## References

- Special Effects und Shaderprogrammierung, chapter 06, Post Processing, *Cel Shading*
- [Paul's Projects – Cel Shading](https://www.paulsprojects.net/opengl/celshading/celshading.html)
