# Changelog

All notable changes to **Sarab** are documented in this file.

## [0.2.0] - 2026-12-27

### Added
- **GPU-Accelerated 2K/4K @ 60 FPS Video Engine (`worker/platform/video_d3d11.c`)**:
  - Native Windows Media Foundation (`IMFSourceReader` + `IMFDXGIDeviceManager`) + `ID3D11VideoProcessorBlt` + DirectComposition swapchain presentation behind `SHELLDLL_DefView`.
  - Supports local `.mp4`, `.m4v`, `.mov`, `.webm`, and `.mkv` files in `%USERPROFILE%\Videos\Sarab` (or `Pictures\Sarab`) with aspect-preserving GPU cover-crop scaling and seamless looping (~1.2–2.2 ms/frame, ~101 MB WS / ~120 MB private RAM on `2560×1440 @ 60 FPS`).
  - Automatic cleanup of D3D11/MF resources when switching back to procedural scenes or pictures.
  - Restores the saved `selection.json` wallpaper automatically on worker startup.
- **YouTube Wallpaper Support (`core/src/youtube.blood`, `manager/src/main.blood`)**:
  - Strict YouTube URL/ID parsing (`watch?v=`, `youtu.be/`, `/shorts/`, `/live/`, `/embed/`) and `youtube.json` persistence.
  - Non-blocking background downloader in `Sarab Manager` with `1080p` / `2K` / `4K` resolution selector, thumbnail previews, and automatic `yt-dlp.exe` bootstrap on first use.
  - Added `Videos` and `YouTube` library filter tabs and `Videos` folder shortcut.

## [0.1.0] - 2026-12-27

### Added
- **Sarab Core (`core/`)**: Deterministic Q15 procedural scenes (`aurora`, `dunes`, `nebula`), library catalog, atomic JSON config/selection/status protocol, and pixel conversion helpers with 37 unit tests.
- **Lightweight Win32 Worker (`worker/` -> `sarab.exe`)**:
  - `Progman` / `WorkerW` desktop embedding behind `SHELLDLL_DefView` with Explorer restart recovery.
  - System tray menu (*Next wallpaper*, *Pause wallpaper*, *Open Sarab library...*, *Start with Windows*, *Exit Sarab*).
  - Automatic pause on fullscreen apps, battery saver, and session lock.
  - Static picture support (`PNG`, `JPEG`, `WebP`, `BMP`, first-frame `GIF`) and CLI flags (`--render`, `--probe`, `--version`, `--help`).
- **Native Manager UI (`manager/` -> `sarab-manager.exe`)**:
  - Built with `pkg/ui` (D3D12 + DirectWrite) featuring live-rendered scene thumbnails, picture library filtering, quality (`Low`/`Balanced`/`High`) and FPS (`15`/`24`/`30`/`60`) controls, auto-pause toggles, and live worker telemetry with unit tests.
- **Documentation & Benchmarks**: Bilingual documentation (`README.md`, `docs/README.ar.md`), measured performance & limitations (`docs/benchmarks-and-limitations.md`), MIT license, and `tools/gen_tables.py`.
