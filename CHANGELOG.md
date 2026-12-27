# Changelog

All notable changes to **Sarab** are documented in this file.

## [0.3.2] - 2026-12-27

### Added & Improved
- **Native Brand & System Tray Icons (`assets/sarab.ico`, `tools/gen_icon.py`, `worker/platform/win32_host.c`)**:
  - Generated a multi-resolution (`16`–`256` px) Sarab mirage icon and embedded it natively via Blood's `windows: Windows { icon, product, description, ... }` manifest metadata into both `sarab.exe` and `sarab-manager.exe` (Explorer icons, taskbar, window titlebar, and PE version info).
  - Updated the worker system tray icon in `win32_host.c` to load resource icon ID `1` with a matching 32×32 fallback pixel bitmap (`assets/sarab_icon_rgba.h`).
- **Studio Nocturne Vector Icons & Layout Polish (`manager/src/icons.blood`, `manager/src/main.blood`)**:
  - Added 26 crisp GPU vector icons rendered via `ui.View.canvas_static_styled` / `ui.View.canvas` across the topbar (Sarab emblem, search, Downloads, Next, Pause/Resume, Start/Stop), YouTube stream bar (with animated resolving spinner), library tabs/folders, card titles & placeholders, inspector sections, and the slide-out Downloads overlay.
  - Wrapped Search and YouTube inputs in unified bordered containers, clamped overly long active status titles cleanly, fixed modal `v.stack` height for the Downloads drawer overlay, and refined default window sizing (`1260×820`) so all tabs and actions fit without truncation.

## [0.3.1] - 2026-12-27

### Fixed
- **Seamless Zero-Stall Video Looping & Pre-Caching (`worker/platform/video_d3d11.c`, `worker/src/main.blood`, `core/src/paths.blood`)**:
  - Replaced synchronous worker-thread frame reading and `SetCurrentPosition(0)` stream seeks with a dedicated background decode thread (`SARAB_DEC_Q_CAP = 8`) and pre-rolled standby `IMFSourceReader`, eliminating multi-second stalls at loop boundaries.
  - Added background WinHTTP stream pre-caching (`cache\streams\<id>.mp4`, up to `150 MB`, trimmed to recent entries) with optional local `ffmpeg.exe` faststart remuxing so looped streams promote automatically to disk playback.
- **Background Download & Resolve Launcher (`manager/platform/win32_exec.c`, `manager/src/main.blood`)**:
  - Added `HostManager.spawn_quiet` / `kill_pid` using Win32 `CreateProcessW(..., CREATE_NO_WINDOW)` with escaped wide arguments, fixing silent `powershell.exe` launch failures under detached spawns so YouTube downloads, Pause/Resume/Cancel, and stream lookups start reliably from `sarab-manager.exe`.
  - Added `Save-CachedStream` offline promotion in `yt_download.ps1`, better `yt-dlp` error reporting (`Get-YtFailure`), and clean removal of `cache\streams\<id>.mp4` / `*.direct.part.mp4*` on `DropCache`.
- **Direct HTTPS MP4 Stream Selection (`core/src/youtube.blood`, `core/src/youtube_tests.blood`)**:
  - Updated `youtube_stream_format_spec` to `bv*[height<=${h}][ext=mp4][protocol=https]` with `YOUTUBE_FORMAT_SORT = "res,fps,vcodec:h264"` and rejected `/manifest/`, `.m3u8`, and `.mpd` playlist URLs in `is_stream_usable`.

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
