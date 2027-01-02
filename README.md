<div align="center">

# Sarab (سراب)

**An ultra-lightweight desktop wallpaper engine for Windows 10/11, written in [Blood](https://github.com/anomalyco/blood).**

~8.1 MB private RAM while animating behind your desktop icons. Zero Electron. Zero WebView2.

[![Release](https://img.shields.io/github/v/release/ody09/sarab?display_name=tag&style=flat-square&color=2dd4bf)](https://github.com/ody09/sarab/releases/latest)
[![CI](https://img.shields.io/github/actions/workflow/status/ody09/sarab/ci.yml?branch=main&style=flat-square&label=build)](https://github.com/ody09/sarab/actions)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-0f172a?style=flat-square)](https://github.com/ody09/sarab/releases/latest)
[![Language](https://img.shields.io/badge/language-Blood%200.0.25-e8605b?style=flat-square)](https://github.com/anomalyco/blood)
[![Worker RAM](https://img.shields.io/badge/worker%20RAM-~8.1%20MB%20private-14b8a6?style=flat-square)](#measured-benchmarks)
[![License: MIT](https://img.shields.io/badge/license-MIT-64748b?style=flat-square)](LICENSE)

**English** · [العربية](docs/README.ar.md)

[Download Latest Release](https://github.com/ody09/sarab/releases/latest) · [Features](#features) · [Benchmarks](#measured-benchmarks) · [Build from Source](#build-from-source) · [Roadmap](#limitations--roadmap)

<br>

<img src="assets/manager-preview.png" alt="Sarab Desktop Wallpaper Manager" width="880">

</div>

---

## Why Sarab?

Most modern wallpaper engines bundle a Chromium/WebView2 runtime or a 100+ MB media library (`libmpv`) just to run in the background. **Sarab** splits the background engine from the settings UI and uses Windows' own GPU video decoder:

1. **Background Worker (`sarab.exe`)** — A tiny headless-window Win32 process (`SUBSYSTEM:WINDOWS`) linked to a minimal C desktop shim (`worker/platform/win32_host.c` + `video_d3d11.c`).
   - **Procedural scenes & static images:** **~8.1 MB private RAM** (`~16.4 MB` working set) at `Low @ 30 FPS`.
   - **2K / 4K @ 60 FPS GPU Videos & YouTube:** Uses Windows Media Foundation (`IMFSourceReader` + `IMFDXGIDeviceManager`) + `ID3D11VideoProcessorBlt` + DirectComposition swapchains for hardware-accelerated playback at **~100–120 MB private RAM** and **~1–2 ms/frame** (~0–1% CPU) — nearly **3x lighter** than `libmpv`-based engines.
2. **Library & Settings Manager (`sarab-manager.exe`)** — A native GPU-accelerated Blood UI (`pkg/ui` over Direct3D 12 + DirectWrite) to browse scenes/pictures/videos, paste YouTube URLs (`1080p` / `2K` / `4K`), adjust quality/FPS, and inspect live telemetry. A full slide-out **Settings** drawer (open from the topbar gear, the inspector's *All settings*, or `sarab-manager.exe --settings`) covers performance, power, startup, storage and About. Closing the window drops UI memory to **0 MB**.
3. **Pure Core (`core/`)** — Tested, deterministic domain logic for scenes, library catalog, YouTube URL validation, configuration, and atomic IPC.

---

## Built-in Procedural Scenes

| Aurora Veil (`scene:aurora`) | Dune Twilight (`scene:dunes`) | Nebula Drift (`scene:nebula`) |
| :---: | :---: | :---: |
| ![Aurora Veil](assets/promo-aurora.png) | ![Dune Twilight](assets/promo-dunes.png) | ![Nebula Drift](assets/promo-nebula.png) |
| Emerald & violet curtains over a polar ridge | Desert sun sinking behind layered dunes | Violet & teal filaments drifting across deep space |

Plus support for:
- **Local static pictures** (`PNG`, `JPEG`, `WebP`, `BMP`, first-frame `GIF`) in `%USERPROFILE%\Pictures\Sarab`
- **Local high-res / 60 FPS videos** (`MP4`, `MKV`, `WebM`, `MOV`, `M4V`) in `%USERPROFILE%\Videos\Sarab` (or `Pictures\Sarab`)
- **YouTube wallpapers (`1080p` / `2K` / `4K` @ 60 FPS)** — paste any YouTube link in `Sarab Manager` to stream live directly over HTTPS with background pre-caching and smooth looping, or download offline with Pause/Resume/Cancel controls
- **Edge-to-edge video fill** — baked-in black letterbox/pillarbox bars are detected and trimmed automatically (also in thumbnails), and decoder alignment padding is excluded via the Media Foundation display aperture, then the picture is center-cropped to cover the monitor

---

## Download & Quick Start (Windows 10/11 x64)

1. Download **`Sarab-v0.4.1-win64.zip`** from the [**Latest Release**](https://github.com/ody09/sarab/releases/latest). The archive is portable (no installer, unsigned binaries — Windows SmartScreen may warn; choose *More info → Run anyway*).
2. Extract the archive anywhere (e.g. `C:\Program Files\Sarab` or `Desktop\Sarab`).
3. Run **`sarab-manager.exe`** to open the library, pick a scene/picture/video or paste a YouTube link, and click **Start worker**.
4. Drop images into `%USERPROFILE%\Pictures\Sarab` or videos into `%USERPROFILE%\Videos\Sarab` and click **Refresh**.
5. Open **Settings** (topbar gear, inspector *All settings*, or `sarab-manager.exe --settings`) to tune quality/FPS, default YouTube height (`1080p`/`2K`/`4K`), auto-pause, *Start Sarab with Windows*, cache cleanup, or reset defaults.

> **System Tray Controls:** Right-click the Sarab tray icon for *Next wallpaper*, *Pause wallpaper*, *Open Sarab library...*, *Start with Windows*, and *Exit Sarab*.

---

## Features

- **Ultra-low memory footprint:** ~8.1 MB private RAM (`16.4 MB` working set) on default `Low @ 30 FPS`.
- **Smart auto-pause:** Automatically pauses rendering when a fullscreen app is active, Windows battery saver is enabled, or your session is locked (`WTS` + desktop input probe).
- **Per-monitor support & DPI awareness:** Per-monitor V2 DPI aware with independent scaled render buffers and Explorer-restart (`TaskbarCreated`) recovery.
- **Full-screen video fit:** Media Foundation display apertures are honored (so `1920x1088` decoder alignment surfaces render as `1920x1080`), and uniform near-black letterbox/pillarbox bars baked into a video are auto-detected (sampled once per second, confirmed over 2 checks) and cropped before cover-scaling to the monitor; full-frame videos and dark fades are left untouched by safety guards.
- **Settings drawer:** Right-side overlay with **Performance** (quality, scene FPS, default YouTube quality persisted as `yt_height`), **Power & Pausing** (fullscreen, battery saver, always-on lock pause), **Startup & System** (per-user autostart via `HKCU\...\Run`, no admin), **Library & Storage** (open Pictures/Videos/Data folders, clear thumbnail and stream caches while keeping offline MP4s), **About** (version, worker state, GitHub links), plus **Reset defaults** and **Done**; closes with *Esc*, *Done*/*Close*, or clicking outside.
- **Zero-dependency portable binaries:** Only standard Windows system DLLs (`user32`, `gdi32`, `d3d12`, `dwrite`, `dwmapi`, `wtsapi32`, etc.); YouTube support bootstraps `yt-dlp.exe` into `%LOCALAPPDATA%\Sarab\bin` on first use (and uses `ffmpeg.exe` when present for faststart remuxing).
- **Hand-editable atomic IPC (`%LOCALAPPDATA%\Sarab`):** `config.json`, `selection.json`, `status.json`, and `control.txt`.

---

## Measured Benchmarks

Measured on Windows 11 x64 (`2560×1440`, 150% DPI) via live `status.json` telemetry and Windows process counters:

| Preset | Wallpaper | Render Size | Actual FPS | Frame Time | Working Set | Private RAM |
|---|---|---:|---:|---:|---:|---:|
| **Low @ 30 FPS** *(default)* | `scene:aurora` | `1280×720` | ~28.4 fps | 11–18 ms | ~16.4 MB | **~8.1 MB** |
| **Low @ 30 FPS** *(default)* | `scene:dunes` | `1280×720` | ~30.0 fps | ~7 ms | ~16.4 MB | **~8.1 MB** |
| **Low @ 30 FPS** *(default)* | `scene:nebula` | `1280×720` | ~28–32 fps | 8–19 ms | ~16.4 MB | **~8.1 MB** |
| **Low @ 30 FPS** *(default)* | `picture:*.png/jpg` | `1280×720` | static | 0 ms idle | ~17.0 MB | **~8.1 MB** |
| **GPU Video (2K @ 60 FPS)** | `video:*.mp4` / `youtube:*` | `2560×1440` | ~60 fps | **1.2–2.2 ms** | ~101.2 MB | **~120.0 MB** |
| **Balanced @ 30 FPS** | `scene:aurora` | `1708×960` | ~29 fps | 12–27 ms | ~19.2 MB | **~11.0 MB** |
| **High @ 60 FPS** | `scene:aurora` | `2560×1440` | ~16 fps | ~61 ms | ~27.4 MB | **~18.7 MB** |

See [docs/benchmarks-and-limitations.md](docs/benchmarks-and-limitations.md) for full methodology and comparison notes.

---

## Architecture

```text
  sarab-manager.exe (pkg/ui + D3D12)          sarab.exe (Blood Worker + Win32 C Shim)
  ┌────────────────────────────────┐          ┌─────────────────────────────────────┐
  │  Browse scenes & pictures      │          │  Single-instance mutex              │
  │  Preview & edit config         │──IPC──►  │  Progman / WorkerW desktop embed    │
  │  Poll live telemetry           │◄─JSON──  │  Zero-alloc Q15 scene render loop   │
  └────────────────────────────────┘          │  Tray menu, autostart & auto-pause  │
     0 MB RAM when closed                     └─────────────────────────────────────┘
                                                 ~8.1 MB private RAM while running
```

### Worker CLI

```text
sarab                                          Run the background wallpaper worker
sarab --render <scene> <w> <h> <ms> <out.png>  Render one deterministic scene frame to PNG
sarab --probe                                  Print desktop embedding & monitor diagnostics
sarab --version                                Print version
sarab --help                                   Print CLI usage
```

---

## Build from Source

### Prerequisites
- **Windows 10/11 x64**
- **[Blood `0.0.25`](https://github.com/anomalyco/blood/releases)** on `PATH`
- **LLVM / Clang 16+** (`$env:BLOOD_CC = "...\clang.exe"`) + **MSVC Build Tools / Windows SDK**

### Commands (PowerShell)

```powershell
git clone https://github.com/ody09/sarab.git
cd sarab

# Run all checks, lint, and unit tests
blood check
blood lint
blood test core
blood test manager

# Build worker and manager binaries
blood build worker -o dist/sarab.exe
blood build manager -o dist/sarab-manager.exe
```

---

## Limitations & Roadmap

We keep limitations transparent:
- **No web/HTML, Live2D, or `.pkg` Workshop archives yet:** Supported formats are built-in procedural scenes, static images (`PNG`/`JPEG`/`WebP`/`BMP`/1st-frame `GIF`), local videos (`MP4`/`MKV`/`WebM`/`MOV`/`M4V`), and YouTube URLs.
- **CPU procedural scenes vs GPU video:** Video playback (`MP4`/YouTube) runs on the GPU (`D3D11` + `Media Foundation`), while the built-in procedural scenes run on CPU (`Low`/`Balanced` recommended).
- **YouTube codec note:** On Windows 10/11, 2K/4K YouTube streams (`VP9`/`AV1`) use the built-in Microsoft VP9/AV1 Video Extensions (installed by default on Windows 11; available free from Microsoft Store on Windows 10).
- **Custom desktop shells:** If you run a third-party desktop shell that paints its own opaque full-screen cover window above `Progman`, Windows composites that opaque shell window over Sarab even though Sarab is correctly parented behind `SHELLDLL_DefView`.
- **Testing coverage & packaging:** Benchmarks and manager tests were run on Windows 11 x64 at `2560×1440` with 150% DPI; the worker was verified through `--render`/status telemetry and direct captures of the `SarabWallpaper.Surface` desktop surface (the custom shell in the test environment hides `Progman` layers behind it). Video fill fixes (aperture + baked-bar trimming) were checked against the reported YouTube wallpaper and synthetic full-frame, letterboxed, and pillarboxed videos. A standard Explorer desktop, multi-monitor layouts, and Windows 10 were not directly verified in this environment, and no long-duration soak test has been run. Distribution is a portable `.zip` only (no installer, no code signing).
- **Planned next:** GPU-accelerated procedural shaders and interactive/audio-reactive presets.

---

## Contributing & License

Contributions, bug reports, and ideas are welcome — see [CONTRIBUTING.md](CONTRIBUTING.md) and [CHANGELOG.md](CHANGELOG.md).

Licensed under the [MIT License](LICENSE).
