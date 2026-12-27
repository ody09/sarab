#ifndef SARAB_HOST_H
#define SARAB_HOST_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_WINNT
#define WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <stdint.h>

#define SARAB_MAX_MONITORS 16

// Event bits returned by sarab_host_poll.
#define SARAB_EV_QUIT 1u
#define SARAB_EV_NEXT 2u
#define SARAB_EV_TOGGLE_PAUSE 4u
#define SARAB_EV_REEMBED 8u
#define SARAB_EV_MONITORS 16u
#define SARAB_EV_REPAINT 32u

// Pause bits returned by sarab_host_pause_flags (bit 1 = user, owned by Blood).
#define SARAB_PAUSE_FULLSCREEN 2u
#define SARAB_PAUSE_BATTERY 4u
#define SARAB_PAUSE_LOCKED 8u

// Embed modes.
#define SARAB_EMBED_PENDING 0
#define SARAB_EMBED_RAISED 1
#define SARAB_EMBED_CLASSIC 2
#define SARAB_EMBED_WORKER 3

typedef struct SarabVideo SarabVideo;

typedef struct SarabMon {
    RECT rect;   // virtual-screen physical pixels
    int primary;
    HWND hwnd;   // wallpaper child window when embedded
} SarabMon;

typedef struct SarabHost {
    HINSTANCE inst;
    HANDLE mutex;
    HICON icon;
    HWND observer;
    UINT msg_taskbar_created;
    int tray_added;

    uint32_t events;
    int quit;
    int need_reembed;

    SarabMon mons[SARAB_MAX_MONITORS];
    int mon_count;
    uint32_t mon_gen;

    int embed_mode;
    HWND parent;
    int raised_style; // child windows created with WS_EX_LAYERED
    int video_mode;   // 1 = use WS_EX_NOREDIRECTIONBITMAP for DirectComposition video

    int session_notified;
    int session_locked;
    int desktop_locked;
    int fullscreen;
    int battery_saver;

    int user_paused;
    uint32_t pause_flags;
    ULONGLONG state_checked_ms;
    wchar_t tip[128];

    SarabVideo *video;
} SarabHost;

int sarab_host_ensure_embed(SarabHost *h);
int32_t sarab_host_reembed(int64_t handle);
void sarab_video_on_monitors_rebuilt(SarabHost *h);
void sarab_video_destroy_internal(SarabHost *h);

#endif
