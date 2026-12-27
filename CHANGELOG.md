# Changelog

All notable changes to **Sarab** are documented in this file.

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
