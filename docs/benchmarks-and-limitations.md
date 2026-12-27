# Sarab Benchmarks & Limitations

## Architecture Decisions Behind Low Memory

1. **Worker / Manager split**: `pkg/ui` brings in D3D12, DirectWrite, glyph atlases, and retained UI state (~200 MB working set in a baseline window). Keeping `sarab.exe` free of `pkg/ui` and using a direct Win32 + GDI `StretchDIBits` host (`worker/platform/win32_host.c`) keeps the always-running background process around **8–11 MB private bytes**.
2. **Preallocated per-monitor buffers**: `worker/src/main.blood` allocates each monitor's `frame` (`Vec<u32>`) and `scratch` (`Vec<i32>`) once per monitor-layout or quality change, so steady-state frame rendering performs zero heap allocations.
3. **Deterministic Q15 LUT scenes**: `core/src/tables.blood` (generated offline by `tools/gen_tables.py`) stores integer sine and color gradient lookup tables so procedural scenes render with integer math.

## Measured Performance (`2560×1440`, `150%` DPI, Windows 11 x64)

Measured via `status.json` (`memory_bytes`, `private_bytes`, `frame_us`, `frames` delta over settled ~9 s windows):

| Quality | Scene | Render Size | Measured FPS | Frame Time (`frame_us`) | Working Set | Private Bytes |
|---|---|---|---:|---:|---:|---:|
| Low (50%) | `aurora` | `1280×720` | ~28.4 fps | 11–18 ms | ~16.4 MB | ~8.0–8.2 MB |
| Low (50%) | `dunes` | `1280×720` | ~30.0 fps | ~7 ms | ~16.4 MB | ~8.0–8.2 MB |
| Low (50%) | `nebula` | `1280×720` | ~28–32 fps | 8–19 ms | ~16.4 MB | ~8.0–8.2 MB |
| Balanced (66.7%) | `aurora` | `1708×960` | ~29 fps | 12–27 ms | ~19.2 MB | ~10.9–11.1 MB |
| Balanced (66.7%) | `dunes` | `1708×960` | ~30 fps | 7–14 ms | ~19.2 MB | ~10.9–11.1 MB |
| Balanced (66.7%) | `nebula` | `1708×960` | ~28.6–30 fps | 14–32 ms | ~19.2 MB | ~10.9–11.1 MB |
| High (100%) | `nebula` | `2560×1440` | ~13.6 fps | ~72 ms | — | — |

## Known Limitations & Roadmap

- **CPU software rendering**: Procedural scenes and image blitting run on CPU and present via `StretchDIBits`. `High` (`100%`) at 1440p+ is CPU-intensive on complex scenes like `nebula`. Future work: GPU shader backend (`D3D11`/`D3D12` swapchain per monitor) to drop CPU usage near zero at native 4K.
- **Static pictures only**: `PNG`, `JPEG`, `WebP`, `BMP`, and first-frame `GIF` are supported via Blood's `image` package. Animated GIFs, video (`FFmpeg`/Media Foundation), web views, Live2D, and Steam Workshop `.pkg` archives are out of scope for `0.1.0`.
- **Custom desktop shells**: Sarab embeds as a layered child of `Progman` behind `SHELLDLL_DefView` (or classic `WorkerW`). If a third-party shell draws its own opaque top-level desktop cover window above `Progman`, Windows composites that opaque cover on top of Sarab.
- **Desktop visual testing**: Because `sarab.exe` only displays a window embedded behind desktop icons, headless `--render` PNG output and `--probe` diagnostics are the primary automated checks; full desktop visibility requires standard Windows Explorer without an opaque third-party desktop cover.
