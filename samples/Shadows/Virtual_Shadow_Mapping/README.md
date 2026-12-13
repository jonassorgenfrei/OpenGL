# Virtual / Adaptive Shadow Mapping

OpenGL 3.3 sample mapping an 8192 x 8192 virtual shadow map onto 64 cached
128 x 128 depth pages (4 MiB). Sixteen pinned pages provide a 512 x 512 coarse
fallback; the remaining 48 cache requested detail. Setup, paging, rendering,
and cleanup appear in `main()`. Each PCF tap follows the receiver plane to avoid acne.

After [configuring the repository](../../../README.md), build and run:

```powershell
cmake --build build/windows --config Release --target Virtual_Shadow_Mapping --parallel 2
.\bin\Shadows\Release\Virtual_Shadow_Mapping.exe
```

The numbered render-loop stages show feedback, requests, allocation/eviction,
depth-page rendering, page-table publication, and final lighting.

Controls:

- **Alt + LMB / MMB / RMB**: rotate / pan / dolly; **wheel**: zoom; **R**: reset camera.
- **T**: adaptive / finest virtual / coarse-only shadows.
- **V**: mip colors (orange = fallback); **F / N**: debug panels / table mip.
- **Space / C**: pause streaming / clear cache; **B**: page-render budget.
- **L**: change light and invalidate cache; **[ / ]**: finer / coarser requests.
- **H / Esc**: full controls / exit.

Uses CPU allocation and synchronous feedback readback for a static scene and
fixed directional-light volume. New pages redraw all casters; animation would
need cache invalidation. Adaptive resolution uses screen footprints rather than
the original ASM paper's error metric.

References: [Adaptive Shadow Maps (2001)](https://www.graphics.cornell.edu/pubs/2001/FFBG01.pdf),
[Virtual Shadow Maps overview](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine).
