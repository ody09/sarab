# Changelog

All notable changes to **Sarab** are documented in this file.

## [0.4.1] - 2027-01-02

### Fixed
- **Video Fill / Letterbox & Pillarbox Bars (`worker/platform/video_d3d11.c`)**:
  - **Media Foundation display aperture:** decode format parsing now reads `MF_MT_MINIMUM_DISPLAY_APERTURE` / `MF_MT_GEOMETRIC_APERTURE` (falling back to the native media type's display rectangle) instead of trusting the decoder's padded `MF_MT_FRAME_SIZE`. H.264 1080p streams decoded into `1920x1088` NV12 alignment surfaces (e.g. the reported YouTube wallpaper) are now treated as `1920x1080` active picture, fixing a ~5 px upward shift and a black padding strip at the bottom. The video processor is enumerated with the padded surface size and blits with the aperture source rect. `status.json` / `sarab_video_info` keep reporting the active `1920x1080` dimensions.
  - **Automatic baked-bar trimming:** while playing, the active picture is sampled (GPU staging readback or CPU buffer) at most once per second; uniform near-black rows/columns (>= 98% pixels with level <= 32) are detected as baked matte bars, confirmed after 2 consecutive checks within 2 px, and cropped before the existing aspect-preserving cover scale to the monitor. Safety guards require >= 25% remaining width/height and >= 5% visible detail so dark scenes, fades, and normal full-frame videos are left untouched. Video thumbnails (`--thumb` / `cache\thumbs`) use the same matte trim so cards match the desktop.
  - Verified on the reported YouTube wallpaper (`youtube:9-df96qaBNY`, baked 31 px top / 32 px bottom bars): the 2560x1440 desktop surface now fills edge-to-edge at ~60 fps with no top gap and no bottom padding strip; synthetic full-frame, letterboxed, and pillarboxed test videos confirmed no false-positive cropping and full fill.

### Documentation
- Updated `README.md`, `docs/README.ar.md`, `docs/benchmarks-and-limitations.md`, and `AGENTS.md` for v0.4.1 video fill behavior.

## [0.4.0] - 2027-01-02

### Added
- **Settings Drawer (`manager/src/main.blood`, `manager/src/icons.blood`, `manager/src/model.blood`)**:
  - New right-side overlay drawer with a gear topbar button, inspector *All settings* shortcut, and `sarab-manager.exe --settings` startup flag. Closes via *Close*, *Done*, `Esc`, or clicking the scrim.
  - **Performance:** scene quality (`Low`/`Balanced`/`High`), scene FPS (`15`/`24`/`30`/`60`) with hints, and default YouTube quality (`1080p`/`2K`/`4K`).
  - **Power & Pausing:** pause for fullscreen apps, pause on battery saver, and a permanent note that session lock always pauses.
  - **Startup & System:** *Start Sarab with Windows* toggle writing `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\Sarab` to the quoted sibling `sarab.exe` (no admin, no worker required); verifies the worker binary before enabling (`manager/platform/win32_exec.c`).
  - **Library & Storage:** open Pictures/Videos/Data folders and clear thumbnail or stream caches with inline status notices (offline MP4s in `cache\youtube` are preserved).
  - **About:** version, worker online/PID state, GitHub repository and issue links, and a pinned footer with **Reset defaults** (restores `Config.default()`, preserves `user_paused`, reloads worker) and **Done**.
- **`yt_height` Config Field (`core/src/config.blood`, `core/src/config_tests.blood`, `worker/src/main.blood`)**:
  - Persisted default YouTube height (`1080`/`1440`/`2160`, default `1440`) with normalization, encode/decode, and round-trip tests.
  - Worker `write_config` merges disk `yt_height` so pause/resume/tray config writes never overwrite the manager-owned value.
- **UI Regression Test (`manager/src/ui_tests.blood`)**: overlay drawer wheel-scroll test covering inherited `overlay` layer routing.

### Fixed
- **Overlay Drawer Scrolling & Click Routing (`manager/src/main.blood`)**: removed explicit `overlay: true` from descendants inside the Settings and Downloads drawers (they now inherit the overlay layer), preventing containers from becoming `blocks_input` modal backdrops above scroll routes; Settings content now scrolls to reveal all cards including About/Reset, and the Downloads overlay uses the same corrected structure.

### Documentation
- Updated `README.md` and `docs/README.ar.md` for v0.4.0 (Settings drawer, portable unsigned archive note, limitations).
- Rewrote `docs/benchmarks-and-limitations.md` with GPU video/YouTube figures (`~101.2 MB` WS / `~120.0 MB` private, `1.2–2.2 ms` frame time), settings/cache notes, and current coverage/limitations.
- Updated `AGENTS.md` IPC contract (`yt_height`, `uncache <id>`, `youtube.json`, `yt_downloads.json`, `yt_stream_job.txt`, helper scripts, cache folders, autostart registry value) and UI overlay-layer rule.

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
