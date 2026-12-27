# Dual depth peeling

This sample draws the same overlapping quads as the
[classic depth peeling example](../Order_Independent_Transparency_Depth_Peeling/).
At each pixel, one dual peeling iteration captures the nearest and farthest
remaining transparent layers. The two layers can belong to different quads
at different pixels.

## Step through the layers

The sample starts with two iterations. Press `Down` twice, then press `Up`
one step at a time. Watch the center of the initial view, where all three
transparent quads overlap the opaque red quad.

| Iterations | What you see at the center |
| --- | --- |
| 0 | Only the opaque red background is visible. |
| 1 | Blue is the nearest layer and green is the farthest. Orange is still missing. |
| 2 | Orange fills the gap between blue and green. All three layers contribute. |

Orbit the camera to see the edges of the quads. Where only two transparent
layers overlap, the first iteration already produces the complete result.

| Key | Action |
| --- | --- |
| `Up` / `Down` | Increase / decrease the iteration count |
| `Alt` + left / middle / right mouse button | Orbit / pan / dolly the camera |
| Mouse wheel | Zoom |
| `H` | Show / hide keyboard help |
| `F` | Toggle FPS logging |
| `F2` | Switch to fullscreen |
| `Esc` | Quit |

## How it works

1. [Draw the opaque quad](src/main.cpp) and keep its depth buffer for the
   transparent passes. Depth testing rejects hidden fragments. Disabling depth
   writes lets both near and far transparent fragments pass the test.
2. [Find the initial depth interval](shader/transparent.frag). Each fragment
   outputs `(-z, z)` to an `RG32F` texture. Component-wise `GL_MAX` blending
   gives `(-min(z), max(z))`, so one geometry pass finds both endpoints.
3. Peel the endpoints and use only the fragments strictly between them to
   build the next interval. Two textures alternate as input and output.
   If a single layer remains, it is both endpoints and contributes only once.
4. Accumulate the front layers from near to far and the back layers from far
   to near. Both use premultiplied alpha. The [screen shader](shader/screen.frag)
   places the back layers over the opaque scene, then the front layers over
   that result. Each stack transmits a fraction `1 - alpha` of the color behind it.

For three layers, both examples draw the transparent geometry three times.
Classic peeling needs three passes. Dual peeling needs one setup pass and two
iterations. For six layers, the counts are six and four respectively. This
sample always runs the selected number of iterations, even after every pixel
has an empty interval.
