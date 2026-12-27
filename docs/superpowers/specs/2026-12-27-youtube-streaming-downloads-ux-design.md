# Sarab v0.3.0 — Direct YouTube Streaming, Download Control & UI/UX Overhaul Design

## Intent & Problem

Sarab (`سراب`) users pasting YouTube links currently suffer from three friction points:
1. **Forced upfront download:** Adding a YouTube link blocks until `yt-dlp` downloads the entire MP4 into `%LOCALAPPDATA%\Sarab\cache\youtube\<id>.mp4` before anything renders on the desktop.
2. **Zero download lifecycle control:** Active downloads report only `"downloading"` with no progress percentage, speed, ETA, PID tracking, pause/resume, cancel, or offline file cleanup (delete cached file while keeping the YouTube wallpaper).
3. **Cramped UI/UX & blank video cards:** The Manager has cramped top controls, no instant search or offline filter, blank `"VIDEO · GPU"` placeholders on local videos instead of real video thumbnails, and mixes settings and download state inside one dense inspector.

This design makes **direct live streaming from YouTube** the default when adding a YouTube URL (starting playback directly via Windows Media Foundation `IMFSourceReader` in ~1–2 seconds with zero local video file), adds a complete controllable **Download Manager** (queue/progress, Pause with `.part` preservation, Resume, Cancel, Retry, Delete Offline Copy, Remove Entry), extracts real first-frame thumbnails for local videos, and upgrades `Sarab Manager` into a spacious, scannable studio UI.

## Goals & Non-Goals

### Goals
- **Stream YouTube directly by default:** Resolving a YouTube URL saves entry metadata (`id`, `title`, `width`, `height`, `fps`, `stream_url`, `stream_expires_unix`, `max_height`) plus thumbnail to `youtube.json`, then plays immediately without downloading the video file.
- **Auto-refresh expired stream URLs:** Worker detects expired/missing `stream_url` (`now + 120 >= stream_expires_unix` or MF open/loop failure) and refreshes it transparently via `yt-dlp.exe -g`. Also recover cleanly if looping over HTTPS requires reopening the reader.
- **Prefer local offline MP4 automatically when present:** If `cache\youtube\<id>.mp4` exists, `worker` plays the local file for zero-bandwidth offline playback.
- **Full download lifecycle control:** Users can click **Download / Save Offline** per item (from the YouTube bar or Inspector/Drawer), track live `%`, transferred/total MB, speed, and ETA, **Pause** (stops `yt-dlp` PID while preserving `<id>.part`), **Resume** (continues `--continue` from `.part`), **Cancel** (stops PID and removes `.part`), **Delete Offline Copy** (deletes `<id>.mp4` & `.part` while keeping the wallpaper as a live stream), or **Remove Completely**.
- **Complete UI/UX overhaul (`pkg/ui`):**
  - Clean command header with live status pill, instant search box, and a **Downloads** drawer badge (`ui.kit.drawer`) showing active/paused/recent transfers.
  - Clear primary/secondary YouTube actions: **Stream Live** (default) + **Save Offline** (`Download`), plus quality selector (`1080p` / `2K` / `4K`).
  - Inline live download strip above the grid when an active/paused download exists so users don't have to open the drawer to see `%` or pause/cancel.
  - Filter tabs (`All`, `Scenes`, `Pictures`, `Videos`, `YouTube`, `Offline`) + real extracted thumbnails for local videos (stored in `%LOCALAPPDATA%\Sarab\cache\thumbs\`) + source/state badges (`LIVE`, `OFFLINE`, `DL %`, `PAUSED`, `ACTIVE`).
  - Redesigned Studio Inspector with clean 16:9 hero preview, contextual storage/stream actions, organized settings, and a 2x2 telemetry grid.

### Non-Goals
- Multi-video playlist batch downloading (single video URLs / IDs only).
- Audio playback from YouTube wallpapers (wallpapers remain video-only, lowest latency & lowest RAM).
- Custom HTTP ring-buffer proxy inside `sarab.exe` (ruled out to keep worker RAM near ~100–125 MB).

## Approaches Considered

### Approach 1 (Selected): On-Demand `yt-dlp -g` HTTPS Media Foundation Streaming + Stateful Transfer Jobs (`yt_downloads.json`)
- **How it works:**
  - `yt-dlp -g` resolves a direct `https://rr...googlevideo.com/videoplayback?...` MP4 stream URL; our empirical test verified Windows `MFCreateSourceReaderFromURL` opens and decodes it to D3D11 NV12 at 60 fps natively (`hr=0x00000000`).
  - The URL's `expire=<unix>` parameter (or `now + 5h` fallback) is persisted in `youtube.json` so `worker` knows when to re-resolve via `yt-dlp -g` without forcing an unnecessary network fetch every switch.
  - Optional downloads run via PowerShell + `yt-dlp --newline --progress --continue -o "<id>.part.mp4"` writing atomic progress snapshots to `%LOCALAPPDATA%\Sarab\yt_downloads.json` with exact `pid` so Manager can Pause, Resume, Cancel, Retry, or Delete cleanly.
- **Trade-offs:** Keeps `sarab.exe` ultra-lightweight (~105–125 MB RAM) and simple in C/Blood. Stream-only loops rely on network availability; downloading offline remains 1 click away.

### Approach 2 (Rejected): Embedded Local HTTP Range Proxy inside `sarab.exe`
- **Trade-offs:** Adds TLS/HTTP-206 range state and large in-memory ring buffers inside `sarab.exe`, doubling or tripling worker RAM and duplicating caching that `Save Offline` handles better on disk.

## Architecture & Data Contracts

### 1. Persistent Data (`%LOCALAPPDATA%\Sarab`)
- `youtube.json` (`core/src/youtube.blood`, backward-compatible defaults):
  - `YouTubeEntry { id, title, url, stream_url, stream_expires_unix, max_height, width, height, fps }`
  - Helper `parse_url_expire(stream_url) -> Option<u64>` extracts `expire=<digits>` from `googlevideo.com` URLs.
  - Helper `youtube_stream_format_spec(max_height: u32) -> str` picks compatible MP4 video streams (`bv*[height<=H][ext=mp4]/bv*[height<=H]/b[ext=mp4]/b`).
- `yt_downloads.json` (`core/src/downloads.blood` / `manager/src/model.blood`):
  - `DownloadState`: `Queued | Downloading | Paused | Done | Cancelled | Failed`
  - `DownloadJob { id, title, max_height, state, pid, pct_x10, downloaded_str, total_str, speed_str, eta_str, error, updated_unix }`
  - Serialized atomically as `{ "items": [DownloadJob...] }` so multiple jobs or state transitions (Pause/Resume/Cancel/Retry) survive manager restarts and stay visible in the Downloads drawer.
- `cache\thumbs\<key>.rgba` (`core/src/paths.blood`):
  - Raw `256x144` straight RGBA binary thumbnails (`147456` bytes) generated asynchronously for local videos via `sarab.exe --thumb <video_path> <out.rgba>`.

### 2. Worker (`worker/src/main.blood` & `worker/platform/video_d3d11.c`)
- **CLI:** add `sarab --thumb <video_path> <out.rgba>` backed by `sarab_video_extract_thumb(video_utf8, out_utf8, w, h)` in `video_d3d11.c` (reads up to frame ~10 or first keyframe via `MFCreateSourceReaderFromURL` -> `MFVideoFormat_RGB32`, center-crops & downsamples BGRA->RGBA to `256x144`, writes atomically).
- **Direct HTTPS Streaming & Reconnect Resilience:**
  - `video_d3d11.c` keeps `last_url` (copy of opened path/URL) cleanly freed on close.
  - On `MF_SOURCE_READERF_ENDOFSTREAM`: try `SetCurrentPosition(0)`; if seeking fails (`FAILED(hr)` on a non-seekable HTTP stream), seamlessly reopen `v->reader` on `last_url`.
  - In `worker/src/main.blood`, `resolve_youtube_source(mut w, entry) -> Option<str>`:
    1. If `youtube_video_path` exists on disk -> return local file path.
    2. Else check `entry.stream_url` in memory/youtube.json: if non-empty and (`entry.stream_expires_unix == 0` || `now + 120 < entry.stream_expires_unix`) -> try `stream_url`.
    3. If missing/expired or `video_open` fails -> run `yt-dlp.exe --no-playlist --no-warnings -g -f <fmt> <watch_url>`, update `entry.stream_url` & `stream_expires_unix` in `youtube.json`, and open the fresh URL.

### 3. Manager (`manager/src/model.blood` & `manager/src/main.blood`)
- **YouTube Bar & Actions:**
  - Text field + `1080p | 2K | 4K` segments + **Stream Live** (default primary action, also triggered by Enter) + **Save Offline** (queues full download).
  - Background Stream Resolve (`yt_stream_ps1`): fetches `title/width/height/fps/stream_url` + thumbnail `.jpg`, writes `youtube.json`, immediately activates `youtube:<id>` via worker without downloading the MP4!
  - Background Controlled Download (`yt_dl_ps1`): runs `yt-dlp --no-playlist --newline --progress --continue --no-mtime -f <fmt> -o <id>.part.mp4` parsing progress lines into `yt_downloads.json`, saving `pid` (`$proc.Id`) so Manager can kill the `yt-dlp` PID immediately on Pause (preserving `.part.mp4` / `.part`) or Cancel (removing `.part*`).
- **UI/UX Design Tokens (`Studio Nocturne`):**
  - Canvas `#090D12`, Surface `#10161F`, Card Hover `#17202C`, Well `#0C1117`, Hairline `#243042`, Primary Text `#E8EEF6`, Muted Ink `#8A99AD`, Subtle Ink `#5E6D82`, Accent Teal `#1FE0B8` (On-Accent `#051714`), Amber `#F5A524`, Rose `#F05252`.
  - Clean single-line trimmed titles (`ui.TextTrim.Cap`), search filter, `Offline` tab (`FilterTab.Offline`), active download banner, slide-out `Downloads` drawer (`ui.kit.drawer`), 2x2 telemetry tiles, and contextual Inspector buttons (`Stream Live` vs `Save Offline` vs `Pause/Resume/Cancel` vs `Delete Offline File` / `Remove`).

## Verification Plan
- **Core unit tests (`blood test core`):** URL parsing, `expire=` query parsing, `YouTubeEntry` backward-compatible JSON decode/encode, `DownloadJob` JSON round-trip & progress formatting, cache/thumb path helpers.
- **Manager unit tests (`blood test manager`):** Filter tabs (`All/Scenes/Pictures/Videos/YouTube/Offline`), search query matching, download job state transitions (`Paused`, `Cancelled`, `Downloading`), file byte formatting (`MB` / `KB`), thumbnail loading/cropping.
- **End-to-end live verification:**
  1. `sarab --thumb` extracts a valid `147456`-byte `256x144` RGBA thumbnail from a local MP4 (`galaxy-2k-60fps.mp4`).
  2. Stream-add a YouTube video (no `.mp4` cached) -> `sarab.exe` opens & renders `https://rr...googlevideo.com/...` directly behind `GPUI::Window` (`revealcap.ps1` + `status.json` `frames` advancing at 60fps!).
  3. Trigger Save Offline -> Pause mid-download (verify `.part` preserved) -> Resume -> Download completes cleanly, then test Delete Offline File (MP4 deleted, wallpaper stays in library as stream!).
  4. Launch compiled `dist\sarab-manager.exe`, capture live screenshot, and critique with `frontend-design` standards via `read_file`.
