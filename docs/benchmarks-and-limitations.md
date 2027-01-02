# Sarab Benchmarks & Limitations

## Architecture Decisions Behind Low Memory

1. **Worker / Manager split**: `pkg/ui` brings in D3D12, DirectWrite, glyph atlases, and retained UI state (~200 MB working set in a baseline window). Keeping `sarab.exe` free of `pkg/ui` and using a direct Win32 + GDI `StretchDIBits` host (`worker/platform/win32_host.c`) keeps the always-running procedural/image worker around **8–11 MB private bytes**, while closing `sarab-manager.exe` releases the UI process completely (0 MB).
2. **GPU-only media path**: Local videos and YouTube streams never pass through CPU pixel buffers. `worker/platform/video_d3d11.c` decodes with Windows Media Foundation (`IMFSourceReader` + `IMFDXGIDeviceManager`) and presents with `ID3D11VideoProcessorBlt` + DirectComposition swapchains, so video memory stays in GPU resources (~100–120 MB process RAM including the native decode pipeline).
3. **Preallocated per-monitor buffers**: `worker/src/main.blood` allocates each monitor's `frame` (`Vec<u32>`) and `scratch` (`Vec<i32>`) once per monitor-layout or quality change, so steady-state procedural frame rendering performs zero heap allocations.
4. **Deterministic Q15 LUT scenes**: `core/src/tables.blood` (generated offline by `tools/gen_tables.py`) stores integer sine and color gradient lookup tables so procedural scenes render with integer math.

## Measured Performance (`2560×1440`, `150%` DPI, Windows 11 x64)

### Procedural scenes (CPU)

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

### Videos & YouTube (GPU)

| Source | Render Size | Measured FPS | Frame Time | Working Set | Private Bytes |
|---|---|---:|---:|---:|---:|
| Local video (`MP4`/`MKV`/`WebM`/`MOV`/`M4V`) or YouTube (`2K` @ 60 FPS) | `2560×1440` | ~60 fps | **1.2–2.2 ms** | ~101.2 MB | **~120.0 MB** |

These figures were recorded on the same test machine via live `status.json` telemetry and Windows process counters while a `2K` @ 60 FPS video played through the GPU path. YouTube `1080p`/`2K`/`4K` quality is selected in the manager (topbar selector or Settings → *Default YouTube quality*; persisted as `yt_height` in `config.json`).

**Video fill (v0.4.1):** The video path honors the Media Foundation display aperture (`MF_MT_MINIMUM_DISPLAY_APERTURE` / `MF_MT_GEOMETRIC_APERTURE`, fallback to the native media type's display rect), so decoder alignment padding (e.g. `1920x1088` NV12 surfaces for 1080p H.264) is excluded and the logical picture size stays `1920x1080`. Baked letterbox/pillarbox bars are detected on the decoded picture (sampled at most once per second via a cached staging readback on the GPU path, or directly on the CPU fallback buffer; a row/column is a bar at >= 98% pixels <= 32, confirmed over 2 checks within 2 px, requiring >= 25% remaining width/height and >= 5% visible picture detail) and cropped before cover-scaling; thumbnails apply the same trim. Verified on `youtube:9-df96qaBNY` (baked 31 px top / 32 px bottom bars): `status.json` reported `render_width=1920`, `render_height=1080`, `fps=60`, `frame_us` ~272–337, and the 2560×1440 `SarabWallpaper.Surface` capture filled edge-to-edge (top row mean green ~89, bottom rows dark content with variance, no uniform padding strip). Synthetic full-frame, letterboxed (`1920x1080` frame with `1920x800` picture), and pillarboxed (`800x1080` picture) test videos kept a red border on every edge of the full-frame case and filled edge-to-edge for both matted cases.

## Settings & Storage Notes

- **Settings drawer** (`sarab-manager.exe`, also `--settings`): Performance (scene quality, scene FPS, default YouTube height), Power & Pausing (fullscreen apps, battery saver; session lock is always on), Startup & System (per-user autostart via `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`), Library & Storage (open folders, clear caches), About (version, worker state, GitHub links), and *Reset defaults*.
- **Caches under `%LOCALAPPDATA%\Sarab\cache`:** `thumbs` (local video thumbnails), `streams` (pre-cached YouTube stream segments), and `youtube` (offline MP4s and thumbnails). *Clear thumbnails* and *Clear stream cache* only delete regular files in `thumbs`/`streams` and never touch offline MP4s in `youtube`; thumbnails regenerate automatically.
- **Autostart:** enabling *Start Sarab with Windows* points the `Sarab` Run value at the `sarab.exe` next to `sarab-manager.exe`; removing it leaves the registry clean.

## Known Limitations & Roadmap

- **CPU procedural scenes**: Built-in scenes and static image blitting run on the CPU and present via `StretchDIBits`. `High` (`100%`) at 1440p+ is CPU-intensive on complex scenes like `nebula`; `Low`/`Balanced` are recommended for scenes. Videos and YouTube use the GPU path above. Future work: GPU shader backend for procedural scenes.
- **Media Foundation & codecs**: Video playback requires Windows 10/11 x64 with Media Foundation and a working hardware/system decoder. On Windows 10, 2K/4K YouTube streams (`VP9`/`AV1`) rely on the free Microsoft VP9/AV1 Video Extensions (preinstalled on Windows 11).
- **YouTube requires `yt-dlp`:** First use of YouTube stream resolution auto-downloads `yt-dlp.exe` into `%LOCALAPPDATA%\Sarab\bin`; offline downloads and stream URL refreshes need network access and a current `yt-dlp`. `ffmpeg.exe` is optional and used for faststart remuxing when present. Direct HTTPS stream URLs expire and are refreshed by the manager/worker through `yt-dlp -g`.
- **Supported formats only**: Built-in procedural scenes, static pictures (`PNG`, `JPEG`, `WebP`, `BMP`, first-frame `GIF`), local videos (`MP4`, `MKV`, `WebM`, `MOV`, `M4V`), and YouTube links. No web/HTML views, Live2D, animated GIFs, or Steam Workshop `.pkg` archives.
- **Custom desktop shells**: Sarab embeds as a layered child of `Progman` behind `SHELLDLL_DefView` (or classic `WorkerW`). If a third-party shell draws its own opaque top-level desktop cover window above `Progman`, Windows composites that opaque cover on top of Sarab.
- **Testing coverage**: Benchmarks, UI tests, and manager checks ran on Windows 11 x64 at `2560×1440` with 150% DPI. Worker output was verified through `--render` PNG output, `--probe` diagnostics, `status.json` telemetry, and direct `PrintWindow` captures of the `SarabWallpaper.Surface` desktop surface (a custom shell covered `Progman` in the test environment, so a visible standard Explorer desktop was not checked). Video fill was checked on the reported YouTube wallpaper and synthetic full-frame/letterboxed/pillarboxed videos. A standard Explorer desktop, multi-monitor layouts, and Windows 10 were not directly verified here, and no long-duration soak test has been run.
- **Packaging**: Distribution is a portable `.zip` only (no installer). `sarab.exe` and `sarab-manager.exe` are unsigned, so Windows SmartScreen may show a warning on first launch. There is no auto-updater.
