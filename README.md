<div align="center">

# Sarab (سراب)

**An ultra-lightweight desktop wallpaper engine for Windows 10/11, written in [Blood](https://github.com/anomalyco/blood).**

~8.1 MB private RAM while animating behind your desktop icons. Zero Electron. Zero WebView2.

[![Release](https://img.shields.io/github/v/release/ody09/sarab?display_name=tag&style=flat-square&color=2dd4bf)](https://github.com/ody09/sarab/releases/latest)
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

Most modern wallpaper engines bundle a Chromium/WebView2 runtime or an entire game/media framework just to sit in the background. **Sarab** splits the background engine from the settings UI so your desktop stays fast and quiet:

1. **Background Worker (`sarab.exe`)** — A tiny headless-window Win32 process (`SUBSYSTEM:WINDOWS`) linked to a minimal C desktop shim (`worker/platform/win32_host.c`). It embeds behind `SHELLDLL_DefView`, renders deterministic Q15 procedural scenes or static images, manages the system tray, and runs in **~8.1 MB private RAM** (`~16.4 MB` working set) at `Low @ 30 FPS`.
2. **Library & Settings Manager (`sarab-manager.exe`)** — A native GPU-accelerated Blood UI (`pkg/ui` over Direct3D 12 + DirectWrite) to browse scenes/pictures, preview thumbnails, adjust quality/FPS, and inspect live worker telemetry. When you close the manager window, it uses **0 MB RAM** while the worker keeps running.
3. **Pure Core (`core/`)** — Tested, deterministic domain logic for scenes, library catalog, configuration, atomic IPC protocol, and pixel conversion.

---

## Built-in Procedural Scenes

| Aurora Veil (`scene:aurora`) | Dune Twilight (`scene:dunes`) | Nebula Drift (`scene:nebula`) |
| :---: | :---: | :---: |
| ![Aurora Veil](assets/promo-aurora.png) | ![Dune Twilight](assets/promo-dunes.png) | ![Nebula Drift](assets/promo-nebula.png) |
| Emerald & violet curtains over a polar ridge | Desert sun sinking behind layered dunes | Violet & teal filaments drifting across deep space |

Plus support for **local static pictures** (`PNG`, `JPEG`, `WebP`, `BMP`, and first-frame `GIF`) dropped into `%USERPROFILE%\Pictures\Sarab`.

---

## Download & Quick Start (Windows 10/11 x64)

1. Download **`Sarab-v0.1.0-win64.zip`** from the [**Latest Release**](https://github.com/ody09/sarab/releases/latest).
2. Extract the archive anywhere (e.g. `C:\Program Files\Sarab` or `Desktop\Sarab`).
3. Run **`sarab-manager.exe`** to open the library, pick a scene or picture, and click **Start worker** (or run **`sarab.exe`** directly to start in the system tray).
4. Drop your own `PNG` / `JPG` / `WebP` / `BMP` / `GIF` wallpapers into **`%USERPROFILE%\Pictures\Sarab`** and click **Refresh**.

> **System Tray Controls:** Right-click the Sarab tray icon for *Next wallpaper*, *Pause wallpaper*, *Open Sarab library...*, *Start with Windows*, and *Exit Sarab*.

---

## Features

- **Ultra-low memory footprint:** ~8.1 MB private RAM (`16.4 MB` working set) on default `Low @ 30 FPS`.
- **Smart auto-pause:** Automatically pauses rendering when a fullscreen app is active, Windows battery saver is enabled, or your session is locked (`WTS` + desktop input probe).
- **Per-monitor support & DPI awareness:** Per-monitor V2 DPI aware with independent scaled render buffers and Explorer-restart (`TaskbarCreated`) recovery.
- **Zero-dependency portable binaries:** Only standard Windows system DLLs (`user32`, `gdi32`, `d3d12`, `dwrite`, `dwmapi`, `wtsapi32`, etc.).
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
- **Static pictures & procedural scenes only in `0.1.0`:** Video playback (`MP4`/`WebM`), animated GIFs, web/HTML wallpapers, Live2D, and Steam Workshop `.pkg` files are not supported yet.
- **CPU software rendering:** High-resolution (`2560×1440` `High`) procedural scenes like `nebula` are CPU-intensive; the default `Low` or `Balanced` presets are recommended for daily use.
- **Custom desktop shells:** If you run a third-party desktop shell that paints its own opaque full-screen cover window above `Progman`, Windows composites that opaque shell window over Sarab even though Sarab is correctly parented behind `SHELLDLL_DefView`.
- **Planned next:** Hardware-decoded video wallpapers via native Windows Media Foundation + D3D11 (`mfplat` + `d3d11`, zero external DLLs) and GPU-accelerated procedural shaders.

---

## Contributing & License

Contributions, bug reports, and ideas are welcome — see [CONTRIBUTING.md](CONTRIBUTING.md) and [CHANGELOG.md](CHANGELOG.md).

Licensed under the [MIT License](LICENSE).
