# Direct YouTube Streaming, Download Manager & UI/UX Overhaul Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans (or superpowers:subagent-driven-development) with strict TDD (Red -> Verify Red -> Green -> Refactor) per task.

**Goal:** Switch YouTube wallpapers in Sarab to direct live HTTPS streaming by default, add controllable pause/resume/cancel/delete downloads, extract real local video thumbnails, and overhaul `Sarab Manager` UI/UX.

**Architecture:** `core` (`sarab`) owns backward-compatible `YouTubeEntry` (`stream_url`, `stream_expires_unix`, `max_height`), `DownloadJob`/`DownloadStore` JSON serialization, `expire=` URL parsing, and thumbnail cache paths. `worker` (`sarab.exe`) resolves/refreshes direct `yt-dlp -g` URLs on demand, streams HTTPS directly via `MFCreateSourceReaderFromURL` with reconnect-on-loop fallback, and exposes `--thumb <video> <out.rgba>`. `manager` (`sarab-manager.exe`) drives non-blocking Stream vs Save Offline jobs with PID/progress tracking and presents a revamped `pkg/ui` Studio Nocturne workspace with search, `Offline` tab, inline download banner, slide-out Downloads drawer, video thumbnails, and contextual Inspector controls.

**Tech Stack:** Blood `v0.0.25` (`pkg/ui`, `image`, `std.json`, `std.sys.Process`, `std.sys.Fs`), C23 Win32 / D3D11 / Media Foundation / DirectComposition, PowerShell + `yt-dlp.exe`.

**Spec:** [2026-12-27-youtube-streaming-downloads-ux-design.md](file:///C:/Users/albna/Projects/sarab/docs/superpowers/specs/2026-12-27-youtube-streaming-downloads-ux-design.md)

## Global Constraints
- `core/` must remain pure Blood with no C FFI or `pkg/ui` dependencies; all new data helpers covered by unit tests in `blood test core`.
- Worker RAM footprint stays ultra-low (~100–130 MB; no large in-RAM stream buffering proxy).
- Backward-compatible JSON deserialization for existing `v0.2.0` `youtube.json` files without `stream_url` / `stream_expires_unix` / `max_height`.
- Strict TDD per task: write failing test first, run to verify failure, implement minimal passing code, verify green, then refactor.
- Final verification gates: `blood test core`, `blood test manager`, `blood check`, `blood lint`, `blood build worker -o dist/sarab.exe`, `blood build manager -o dist/sarab-manager.exe`.

## Review Focus
1. **Legacy `youtube.json` backward compatibility:** Existing files with `{ id, title, url, width, height, fps }` must decode cleanly with `stream_url = ""`, `stream_expires_unix = 0u64`, `max_height = 1440u32`.
2. **Download pause/cancel file & PID integrity:** Pausing kills `yt-dlp` PID while preserving `.part` files; cancelling deletes partial `.part*` files; deleting cached MP4 while actively playing releases the Windows file handle smoothly before removal.
3. **Expired or unseekable HTTP stream recovery:** `parse_url_expire` extracts `expire=<unix>`; worker refreshes stream URL via `yt-dlp -g` when expired or open fails; `video_d3d11.c` reopens `last_url` if `SetCurrentPosition(0)` fails on an HTTPS stream.
4. **Orphaned download state on manager relaunch:** On startup/poll, if a `DownloadJob` is marked `Downloading` with a dead/stale PID (no running process and job timestamp stale or exited), transition cleanly rather than leaving the UI stuck in `"Downloading"`.
5. **Thumbnail generation safety:** Local video thumbnails extract asynchronously via `sarab.exe --thumb` only for missing `.rgba` caches, validate exact byte size (`256 * 144 * 4 = 147456` bytes), and never block the `pkg/ui` render loop.

---

### Task 1: Core YouTube Stream Fields, Expire Parser, Download Store & Paths

**Files:**
- Modify: `core/src/paths.blood`
- Modify: `core/src/youtube.blood`
- Create: `core/src/downloads.blood`
- Test: `core/src/youtube_tests.blood`
- Create: `core/src/downloads_tests.blood`

**Interfaces:**
- Produces in `core/src/paths.blood`:
  - `pub const DOWNLOADS_FILE: str = "yt_downloads.json"`
  - `pub fn thumbs_cache_dir(data: view str) -> str`
  - `pub fn video_thumb_path(data: view str, file_name: view str) -> str`
  - `pub fn youtube_stream_job_file(data: view str) -> str`
- Produces in `core/src/youtube.blood`:
  - Extended `YouTubeEntry { id, title, url, stream_url: str = "", stream_expires_unix: u64 = 0u64, max_height: u32 = 1440u32, width: u32 = 0u32, height: u32 = 0u32, fps: u32 = 0u32 }`
  - `pub fn parse_url_expire(url: view str) -> Option<u64>`
  - `pub fn is_stream_usable(url: view str, expires_unix: u64, now_unix: u64) -> bool`
  - `pub fn youtube_stream_format_spec(max_height: u32) -> str`
- Produces in `core/src/downloads.blood`:
  - `pub enum DownloadState { Queued Downloading Paused Done Cancelled Failed }`
  - `pub struct DownloadJob { pub id: str = "", pub title: str = "", pub max_height: u32 = 1440u32, pub state: DownloadState = .Queued, pub pid: u64 = 0u64, pub pct_x10: u32 = 0u32, pub downloaded_str: str = "", pub total_str: str = "", pub speed_str: str = "", pub eta_str: str = "", pub error: str = "", pub updated_unix: u64 = 0u64 }`
  - `pub fn decode_downloads(text: view str) -> Vec<DownloadJob>`
  - `pub fn encode_downloads(items: [DownloadJob]) -> str`
  - `pub fn download_state_label(s: DownloadState) -> str`

- [ ] **Step 1 (RED):** Write failing tests in `core/src/youtube_tests.blood` and `core/src/downloads_tests.blood` for legacy `youtube.json` decoding, `stream_url`/`stream_expires_unix`/`max_height` round-trip, `parse_url_expire`, `is_stream_usable`, `thumb_cache` paths, and `DownloadJob` encode/decode/filtering.
- [ ] **Step 2 (Verify RED):** Run `blood test core` and verify compile/assertion failure on missing symbols/functions.
- [ ] **Step 3 (GREEN):** Implement path helpers in `core/src/paths.blood`, extend `core/src/youtube.blood`, and create `core/src/downloads.blood`.
- [ ] **Step 4 (Verify GREEN):** Run `blood test core` and confirm all core tests pass.

---

### Task 2: Worker HTTPS Stream Resilience & `--thumb` Extractor (`video_d3d11.c` + `worker/src/*`)

**Files:**
- Modify: `worker/platform/video_d3d11.c`
- Modify: `worker/src/host.blood`
- Modify: `worker/src/main.blood`

**Interfaces:**
- Produces in `worker/platform/video_d3d11.c` & `worker/src/host.blood`:
  - `fn video_thumb(video_path: [u8], out_path: [u8], w: i32, h: i32) -> i32 = "sarab_video_thumb"`
  - Reconnect-on-seek-failure in `sarab_video_step` using saved `last_url` when streaming HTTPS media.
- Produces in `worker/src/main.blood`:
  - CLI subcommand `sarab --thumb <video_path> <out_rgba_path>` extracting `256x144` RGBA thumbnails.
  - `resolve_youtube_source(mut w: Worker, entry: sarab.Wallpaper) -> Option<str>`: checks cached MP4 -> valid `stream_url` in `youtube.json` -> refreshes via `yt-dlp.exe -g` if expired/missing and updates `youtube.json`.

- [ ] **Step 1 (RED / Test prep):** Add pure stream-selection/update helper test in `core/src/youtube_tests.blood` (or verify `sarab --thumb` contract) and verify `HostSarab.video_thumb` compilation expectation.
- [ ] **Step 2 (GREEN):** Implement `last_url` reopen fallback + `sarab_video_thumb` in `worker/platform/video_d3d11.c`, bind `video_thumb` in `worker/src/host.blood`, wire `--thumb` and `resolve_youtube_source` + auto-refresh retry in `worker/src/main.blood`.
- [ ] **Step 3 (Verify GREEN):** Build `blood build worker -o dist/sarab.exe` and smoke-test `dist\sarab.exe --thumb` on a local MP4 + direct HTTPS streaming of `youtube:AKfsikEXZHM` without cached `.mp4`.

---

### Task 3: Manager Model — Search, Offline Tab, Download Lifecycle Helpers

**Files:**
- Modify: `manager/src/model.blood`
- Modify: `manager/src/model_tests.blood`

**Interfaces:**
- Produces in `manager/src/model.blood`:
  - `pub enum FilterTab { All Scenes Pictures Videos YouTube Offline }`
  - `pub fn entry_is_offline(e: sarab.Wallpaper, cached_yt_ids: [str]) -> bool`
  - `pub fn filter_entries(entries: [sarab.Wallpaper], tab: FilterTab, query: view str, cached_yt_ids: [str]) -> Vec<u64>`
  - `pub fn count_by_kind_and_offline(entries: [sarab.Wallpaper], cached_yt_ids: [str]) -> (u64, u64, u64, u64, u64)`
  - `pub fn format_pct(pct_x10: u32) -> str`
  - `pub fn video_thumb_filename(file_name: view str) -> str`

- [ ] **Step 1 (RED):** Write failing unit tests in `manager/src/model_tests.blood` covering `FilterTab.Offline`, case-insensitive search filtering, `format_pct`, `video_thumb_filename`, and `count_by_kind_and_offline`.
- [ ] **Step 2 (Verify RED):** Run `blood test manager` and verify expected failure.
- [ ] **Step 3 (GREEN):** Implement pure helpers in `manager/src/model.blood`.
- [ ] **Step 4 (Verify GREEN):** Run `blood test manager` and verify all pass.

---

### Task 4: Manager Engine & Studio Nocturne UI/UX Overhaul (`manager/src/main.blood`)

**Files:**
- Modify: `manager/src/main.blood`

**Functionality:**
- **Stream-by-default YouTube helper (`yt_stream.ps1`):** Resolves `id`, `title`, `width`, `height`, `fps`, `stream_url`, `stream_expires_unix`, downloads `.jpg` thumbnail, saves to `youtube.json`, triggers `worker` apply/reload immediately — zero video MP4 download.
- **Controlled Download helper (`yt_download.ps1`):** Launches `yt-dlp --no-playlist --newline --progress --continue -f <fmt> -o <id>.part.mp4`, records PID in `yt_downloads.json`, streams live progress `% / transferred / total / speed / ETA`.
- **Transfer Controls:**
  - `PauseDownload { id }` -> terminates downloader PID & `yt-dlp` children cleanly while keeping `.part*` and marking state `.Paused`.
  - `ResumeDownload { id }` -> relaunches `yt_download.ps1` with `--continue` reusing `.part*`.
  - `CancelDownload { id }` -> terminates PID, deletes `.part*`, sets `.Cancelled`.
  - `DeleteOfflineCopy { id }` -> if active, sends `set` / reloads stream first so Windows releases the MP4 handle, removes `<id>.mp4` & `<id>.part*`, refreshes library keeping YouTube entry as Live Stream!
  - `RemoveYouTube { id }` -> removes entry from `youtube.json` + MP4/part/thumb files cleanly.
- **Background Local Video Thumbnails:** Spawns `sarab.exe --thumb <vid> <cache\thumbs\<name>.rgba>` when missing, loads raw `256x144` RGBA natively in `sync_thumbnails`!
- **Studio Nocturne UI/UX (`frontend-design`):**
  - Top Command Bar: Live Engine Pill, Search Box (`Filter library...`), Downloads Button with active badge (`Downloads` / `Downloads (1)`), Worker controls (`Next`, `Pause`, `Start/Stop Worker`).
  - Library Workspace: Refined Tabs (`All`, `Scenes`, `Pictures`, `Videos`, `YouTube`, `Offline`), YouTube Stream/Download Bar (`Stream Live` primary + `Save Offline` secondary + `1080p|2K|4K`), Inline Active Download Progress Strip, crisp 16:9 Cards with video thumbnails, single-line trimmed titles (`ui.TextTrim.Cap`), and source/state badges (`LIVE`, `OFFLINE`, `DL %`, `PAUSED`, `ACTIVE`).
  - Redesigned Inspector + Slide-out `ui.kit.drawer` Downloads Queue + 2x2 telemetry tiles.

- [ ] **Step 1:** Implement background Stream/Download scripts, PID/transfer control messages, local video RGBA thumbnail loading, and complete UI/UX overhaul in `manager/src/main.blood`.
- [ ] **Step 2:** Run `blood check`, `blood lint`, `blood test core`, `blood test manager`, `blood build worker -o dist/sarab.exe`, `blood build manager -o dist/sarab-manager.exe`.

---

### Task 5: End-to-End Live Verification & Visual Critique

- [ ] Run `dist\sarab.exe --thumb` on a local MP4 and confirm `147456` RGBA bytes written.
- [ ] Remove any cached MP4 test copy for a YouTube wallpaper (or test a fresh ID) and verify `worker` streams directly via HTTPS (`revealcap.ps1` + `status.json` advancing frames at 60 fps).
- [ ] Launch `dist\sarab-manager.exe`, test Search, Offline tab, YouTube Stream Live, Download -> Pause -> Resume -> Complete -> Delete Offline File, and capture screenshot for visual critique via `read_file`.
- [ ] Run full gates (`blood check`, `blood lint`, `blood test core`, `blood test manager`), commit, push, and update GitHub release `v0.3.0`.
