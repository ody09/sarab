# Changelog

All notable changes to **Sarab** are documented in this file.

## [0.3.0] - 2026-12-27

### Added
- **Direct YouTube Live Streaming (Zero-Download Default)**:
  - Resolving a YouTube URL now saves metadata + stream URL (`stream_url`, `stream_expires_unix`, `max_height`) into `youtube.json` and streams directly over HTTPS via Windows Media Foundation + D3D11 DirectComposition in ~1–2 seconds with no local video download required.
  - Worker automatically detects expired stream URLs (and non-seekable loop reconnects in `video_d3d11.c`), refreshing them seamlessly via `yt-dlp -g`.
  - Deferred `video_mode` window switch in `video_d3d11.c` until the first frame is ready, eliminating black flash while buffering streams.
- **Full Download Lifecycle Control (`core/src/downloads.blood`, `manager/src/main.blood`)**:
  - Independent **Download / Save Offline** action alongside **Stream Live**, with live transfer progress (`%`, size, speed, ETA) persisted in `yt_downloads.json`.
  - **Pause** stops `yt-dlp` PID while keeping `.part` files for instant **Resume** (`--continue`); **Cancel** stops PID and cleans `.part*` files.
  - **Delete MP4 (Keep Stream)** uses atomic `uncache <id>` (`Command.DropCache`) so `sarab.exe` releases any open file handle immediately and continues streaming live.
- **Studio Nocturne UI/UX Overhaul & Local Video Thumbnails**:
  - New `sarab --thumb <video> <out.rgba>` extractor generates real `256x144` RGBA frame previews for local videos asynchronously.
  - Redesigned `Sarab Manager` with topbar live search, `Offline` filter tab, inline transfer progress strip, slide-out Downloads Drawer overlay, `ui.TextTrim.Cap` single-line titles, centered card thumbnails, and 2x2 engine telemetry cards.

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
