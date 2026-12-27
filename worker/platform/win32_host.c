// Sarab Win32 desktop host shim.
//
// Narrow C ABI behind the Blood worker: single-instance guard, hidden observer
// window, tray icon and menu, WorkerW / raised-desktop embedding, per-monitor
// child windows, GDI presentation, pause detection (fullscreen, battery saver,
// session lock) and a few process queries.
//
// The worker runs a single-threaded message pump through sarab_host_poll(); no
// Win32 call here spawns threads or callbacks into Blood.

#include "sarab_host.h"
#include <shellapi.h>
#include <shlobj.h>
#include <wtsapi32.h>
#include <dwmapi.h>
#include <psapi.h>
#include <mmsystem.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdio.h>
#include <math.h>

#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x00200000L
#endif
#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif
#ifndef DWMWA_EXTENDED_FRAME_BOUNDS
#define DWMWA_EXTENDED_FRAME_BOUNDS 9
#endif
#ifndef QUNS_RUNNING_D3D_FULL_SCREEN
#define QUNS_RUNNING_D3D_FULL_SCREEN 3
#endif

#define SARAB_WM_TRAY (WM_APP + 1)
#define SARAB_WM_WAKE (WM_APP + 2)

#define SARAB_CMD_OPEN 1
#define SARAB_CMD_NEXT 2
#define SARAB_CMD_PAUSE 3
#define SARAB_CMD_EXIT 4
#define SARAB_CMD_AUTOSTART 5

static const wchar_t SARAB_OBSERVER_CLASS[] = L"SarabObserver.Window";
static const wchar_t SARAB_WALL_CLASS[] = L"SarabWallpaper.Surface";
static const wchar_t SARAB_MUTEX_NAME[] = L"Local\\SarabWorker";

static int g_classes_registered = 0;
static volatile LONG g_host_count = 0;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

static void copy_wstr(wchar_t *dst, size_t cap, const wchar_t *src) {
    if (cap == 0) {
        return;
    }
    size_t i = 0;
    if (src) {
        for (; i + 1 < cap && src[i]; i++) {
            dst[i] = src[i];
        }
    }
    dst[i] = 0;
}

static void set_event(SarabHost *h, uint32_t bits) {
    h->events |= bits;
}

// ---------------------------------------------------------------------------
// Wallpaper windows
// ---------------------------------------------------------------------------

static LRESULT CALLBACK sarab_wall_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SarabHost *h = (SarabHost *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_NCCREATE: {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        if (h) {
            set_event(h, SARAB_EV_REPAINT);
        }
        return 0;
    }
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_WINDOWPOSCHANGING: {
        // Keep the wallpaper at the back of its parent's child order unless it
        // is the only child; Explorer sometimes reorders siblings. Nothing to
        // do for now: embedding is re-verified by the host each poll.
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        if (h) {
            set_event(h, SARAB_EV_MONITORS | SARAB_EV_REEMBED);
        }
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static void destroy_wall_windows(SarabHost *h) {
    sarab_video_on_monitors_rebuilt(h);
    for (int i = 0; i < SARAB_MAX_MONITORS; i++) {
        if (h->mons[i].hwnd) {
            HWND w = h->mons[i].hwnd;
            h->mons[i].hwnd = NULL;
            if (IsWindow(w)) {
                DestroyWindow(w);
            }
        }
    }
}

static void paint_desktop_refresh(SarabHost *h) {
    HWND progman = FindWindowW(L"Progman", NULL);
    if (progman) {
        RedrawWindow(progman, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
    if (h->parent && IsWindow(h->parent) && h->parent != progman) {
        RedrawWindow(h->parent, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
}

// Create one child window per monitor under `parent`. When `after` is not
// HWND_TOP the window is inserted directly behind that sibling.
static int create_wall_windows(SarabHost *h, HWND parent, HWND after, int layered) {
    if (!parent || !IsWindow(parent)) {
        return 0;
    }
    int use_dcomp = h->video_mode ? 1 : 0;
    int use_layered = (!use_dcomp && layered) ? 1 : 0;
    DWORD ex = WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW |
        (use_dcomp ? WS_EX_NOREDIRECTIONBITMAP : (use_layered ? WS_EX_LAYERED : 0));
    DWORD style = WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE;
    for (int i = 0; i < h->mon_count; i++) {
        RECT r = h->mons[i].rect;
        MapWindowPoints(HWND_DESKTOP, parent, (POINT *)&r, 2);
        int w = r.right - r.left;
        int ht = r.bottom - r.top;
        if (w <= 0 || ht <= 0) {
            continue;
        }
        HWND hwnd = CreateWindowExW(ex, SARAB_WALL_CLASS, L"Sarab", style, r.left, r.top, w, ht, parent, NULL,
                                    h->inst, h);
        if (!hwnd) {
            destroy_wall_windows(h);
            return 0;
        }
        if (use_layered) {
            SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
        }
        SetWindowPos(hwnd, after, r.left, r.top, w, ht, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED);
        h->mons[i].hwnd = hwnd;
    }
    for (int i = 0; i < h->mon_count; i++) {
        if (!h->mons[i].hwnd) {
            destroy_wall_windows(h);
            return 0;
        }
    }
    h->raised_style = use_layered;
    return 1;
}

typedef struct FindCtx {
    HWND hwnd;
} FindCtx;

static BOOL CALLBACK find_defview_owner_proc(HWND top, LPARAM lp) {
    FindCtx *c = (FindCtx *)lp;
    if (FindWindowExW(top, NULL, L"SHELLDLL_DefView", NULL)) {
        c->hwnd = top;
        return FALSE;
    }
    return TRUE;
}

typedef struct MonEnum {
    RECT rect[SARAB_MAX_MONITORS];
    int primary[SARAB_MAX_MONITORS];
    int n;
} MonEnum;

static BOOL CALLBACK enum_mon_proc(HMONITOR hm, HDC hdc, LPRECT lprc, LPARAM lp) {
    (void)hdc;
    (void)lprc;
    MonEnum *e = (MonEnum *)lp;
    if (e->n >= SARAB_MAX_MONITORS) {
        return TRUE;
    }
    MONITORINFOEXW mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hm, (MONITORINFO *)&mi)) {
        e->rect[e->n] = mi.rcMonitor;
        e->primary[e->n] = (mi.dwFlags & MONITORINFOF_PRIMARY) ? 1 : 0;
        e->n++;
    }
    return TRUE;
}

// Re-enumerate monitors; on layout change tear down the per-monitor windows and
// bump the generation counter so the worker rebuilds its render targets.
static void recount_monitors(SarabHost *h) {
    MonEnum e;
    memset(&e, 0, sizeof(e));
    EnumDisplayMonitors(NULL, NULL, enum_mon_proc, (LPARAM)&e);
    int same = (e.n == h->mon_count);
    if (same) {
        for (int i = 0; i < e.n; i++) {
            if (!EqualRect(&e.rect[i], &h->mons[i].rect) || e.primary[i] != h->mons[i].primary) {
                same = 0;
                break;
            }
        }
    }
    if (same) {
        return;
    }
    destroy_wall_windows(h);
    for (int i = 0; i < SARAB_MAX_MONITORS; i++) {
        if (i < e.n) {
            h->mons[i].rect = e.rect[i];
            h->mons[i].primary = e.primary[i];
        } else {
            SetRectEmpty(&h->mons[i].rect);
            h->mons[i].primary = 0;
        }
        h->mons[i].hwnd = NULL;
    }
    h->mon_count = e.n;
    h->mon_gen += 1;
    h->need_reembed = 1;
}

// Probe the desktop hierarchy and parent our monitor windows behind the icons.
// Two layouts exist in the wild:
//   * raised desktop (Windows 11 24H2+): SHELLDLL_DefView is a direct child of
//     Progman (which has WS_EX_NOREDIRECTIONBITMAP). We parent to Progman as a
//     layered child inserted right behind SHELLDLL_DefView.
//   * classic (Windows 10 / 11 <= 23H2): SHELLDLL_DefView lives inside a
//     top-level WorkerW and an empty WorkerW sits right behind it in Z-order.
//     We parent to that empty WorkerW.
static int embed(SarabHost *h) {
    h->need_reembed = 0;
    destroy_wall_windows(h);
    h->embed_mode = SARAB_EMBED_PENDING;
    h->parent = NULL;

    recount_monitors(h);
    h->need_reembed = 0;
    if (h->mon_count <= 0) {
        return 0;
    }
    HWND progman = FindWindowW(L"Progman", NULL);
    if (!progman) {
        return 0;
    }
    DWORD_PTR res = 0;
    SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL | SMTO_ABORTIFHUNG, 1000, &res);

    for (int attempt = 0; attempt < 2; attempt++) {
        HWND defview = FindWindowExW(progman, NULL, L"SHELLDLL_DefView", NULL);
        HWND child_worker = FindWindowExW(progman, NULL, L"WorkerW", NULL);
        LONG_PTR exstyle = GetWindowLongPtrW(progman, GWL_EXSTYLE);
        if (defview && (child_worker || (exstyle & WS_EX_NOREDIRECTIONBITMAP))) {
            if (create_wall_windows(h, progman, defview, 1)) {
                h->embed_mode = SARAB_EMBED_RAISED;
                h->parent = progman;
                return 1;
            }
        }
        FindCtx fc;
        fc.hwnd = NULL;
        EnumWindows(find_defview_owner_proc, (LPARAM)&fc);
        if (fc.hwnd) {
            HWND worker = FindWindowExW(NULL, fc.hwnd, L"WorkerW", NULL);
            if (worker && worker != fc.hwnd) {
                if (create_wall_windows(h, worker, HWND_TOP, 0)) {
                    h->embed_mode = SARAB_EMBED_CLASSIC;
                    h->parent = worker;
                    return 1;
                }
            }
            if (create_wall_windows(h, fc.hwnd, HWND_TOP, 0)) {
                h->embed_mode = SARAB_EMBED_CLASSIC;
                h->parent = fc.hwnd;
                return 1;
            }
        }
        if (child_worker) {
            if (create_wall_windows(h, child_worker, HWND_TOP, 1)) {
                h->embed_mode = SARAB_EMBED_WORKER;
                h->parent = child_worker;
                return 1;
            }
        }
        // Some Explorer builds only answer the legacy (0, 0) message pair.
        SendMessageTimeoutW(progman, 0x052C, 0, 0, SMTO_NORMAL | SMTO_ABORTIFHUNG, 1000, &res);
    }
    return 0;
}

static void check_embed_alive(SarabHost *h) {
    if (h->mon_count <= 0) {
        return;
    }
    if (h->embed_mode == SARAB_EMBED_PENDING) {
        h->need_reembed = 1;
        return;
    }
    HWND w = h->mons[0].hwnd;
    if (!w || !IsWindow(w) || GetParent(w) != h->parent) {
        h->need_reembed = 1;
    }
}

// ---------------------------------------------------------------------------
// Pause-state detection
// ---------------------------------------------------------------------------

static int is_shell_class(const wchar_t *cls) {
    static const wchar_t *skip[] = {
        L"Progman", L"WorkerW", L"SHELLDLL_DefView", L"SysListView32", L"Shell_TrayWnd",
        L"Shell_SecondaryTrayWnd", L"MultitaskingViewFrame", L"ForegroundStaging", L"XamlExplorerHostIslandWindow",
    };
    for (size_t i = 0; i < sizeof(skip) / sizeof(skip[0]); i++) {
        if (wcscmp(cls, skip[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int foreground_is_fullscreen(void) {
    HWND fg = GetForegroundWindow();
    if (!fg) {
        return 0;
    }
    wchar_t cls[64];
    cls[0] = 0;
    GetClassNameW(fg, cls, 64);
    if (is_shell_class(cls)) {
        return 0;
    }
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(fg, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
        return 0;
    }
    if (IsIconic(fg) || IsZoomed(fg)) {
        // Minimized or maximized windows are never exclusive fullscreen; a
        // maximized window's DWM frame bounds extend past the monitor edges.
        return 0;
    }
    // A window owned by the shell process itself (custom shells draw their
    // desktop/icon surface this way) is not an exclusive fullscreen app.
    HWND progman = FindWindowW(L"Progman", NULL);
    if (progman) {
        DWORD fg_pid = 0;
        DWORD prog_pid = 0;
        GetWindowThreadProcessId(fg, &fg_pid);
        GetWindowThreadProcessId(progman, &prog_pid);
        if (fg_pid != 0 && fg_pid == prog_pid) {
            return 0;
        }
    }
    RECT fr;
    if (FAILED(DwmGetWindowAttribute(fg, DWMWA_EXTENDED_FRAME_BOUNDS, &fr, sizeof(fr)))) {
        if (!GetWindowRect(fg, &fr)) {
            return 0;
        }
    }
    HMONITOR hm = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!hm || !GetMonitorInfoW(hm, &mi)) {
        return 0;
    }
    RECT r = mi.rcMonitor;
    // A little tolerance for invisible borders on borderless windows.
    return fr.left <= r.left + 1 && fr.top <= r.top + 1 && fr.right >= r.right - 1 && fr.bottom >= r.bottom - 1;
}

static void refresh_state(SarabHost *h) {
    SYSTEM_POWER_STATUS ps;
    memset(&ps, 0, sizeof(ps));
    if (GetSystemPowerStatus(&ps)) {
        h->battery_saver = (ps.SystemStatusFlag == 1) ? 1 : 0;
    } else {
        h->battery_saver = 0;
    }
    h->desktop_locked = 0;
    HDESK desk = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (desk) {
        CloseDesktop(desk);
    } else {
        h->desktop_locked = 1;
    }
    int quns_fs = 0;
    QUERY_USER_NOTIFICATION_STATE qs;
    if (SUCCEEDED(SHQueryUserNotificationState(&qs)) && qs == QUNS_RUNNING_D3D_FULL_SCREEN) {
        quns_fs = 1;
    }
    h->fullscreen = (quns_fs || foreground_is_fullscreen()) ? 1 : 0;
    uint32_t f = 0;
    if (h->fullscreen) {
        f |= SARAB_PAUSE_FULLSCREEN;
    }
    if (h->battery_saver) {
        f |= SARAB_PAUSE_BATTERY;
    }
    if (h->session_locked || h->desktop_locked) {
        f |= SARAB_PAUSE_LOCKED;
    }
    h->pause_flags = f;
}

static uint32_t current_pause_flags(SarabHost *h) {
    uint32_t f = 0;
    if (h->fullscreen) {
        f |= SARAB_PAUSE_FULLSCREEN;
    }
    if (h->battery_saver) {
        f |= SARAB_PAUSE_BATTERY;
    }
    if (h->session_locked || h->desktop_locked) {
        f |= SARAB_PAUSE_LOCKED;
    }
    return f;
}

// ---------------------------------------------------------------------------
// Tray icon, menu, manager and autostart
// ---------------------------------------------------------------------------

static HICON make_icon(void) {
    const int S = 32;
    BITMAPV5HEADER bi;
    memset(&bi, 0, sizeof(bi));
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = S;
    bi.bV5Height = -S;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;
    void *bits = NULL;
    HDC dc = GetDC(NULL);
    HBITMAP color = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, dc);
    if (!color || !bits) {
        return NULL;
    }
    uint32_t *px = (uint32_t *)bits;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            double dx = (double)x + 0.5 - 16.0;
            double dy = (double)y + 0.5 - 16.0;
            double d = sqrt(dx * dx + dy * dy);
            if (d > 15.0) {
                px[y * S + x] = 0u;
                continue;
            }
            double tt = (double)y / 31.0;
            int r = (int)(34.0 + 126.0 * tt);
            int g = (int)(214.0 - 118.0 * tt);
            int b = (int)(198.0 + 46.0 * tt);
            double band = 9.0 + 4.5 * sin(((double)x + (double)y * 0.55) * 0.21);
            if (fabs((double)y - band) < 2.1) {
                r = 240;
                g = 250;
                b = 255;
            }
            double edge = 15.0 - d;
            int a = edge >= 1.6 ? 255 : (int)(255.0 * (edge / 1.6));
            if (a < 0) {
                a = 0;
            }
            px[y * S + x] = ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    }
    static const uint16_t mask_bits[64];
    HBITMAP mask = CreateBitmap(S, S, 1, 1, mask_bits);
    HICON icon = NULL;
    if (mask) {
        ICONINFO ii;
        memset(&ii, 0, sizeof(ii));
        ii.fIcon = TRUE;
        ii.hbmMask = mask;
        ii.hbmColor = color;
        icon = CreateIconIndirect(&ii);
        DeleteObject(mask);
    }
    DeleteObject(color);
    return icon;
}

static void tray_add(SarabHost *h) {
    if (!h->observer) {
        return;
    }
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = h->observer;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = SARAB_WM_TRAY;
    nid.hIcon = h->icon;
    copy_wstr(nid.szTip, 128, h->tip[0] ? h->tip : L"Sarab");
    if (Shell_NotifyIconW(NIM_ADD, &nid)) {
        h->tray_added = 1;
    }
}

static void tray_set_tip(SarabHost *h) {
    if (!h->tray_added) {
        tray_add(h);
        return;
    }
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = h->observer;
    nid.uID = 1;
    nid.uFlags = NIF_TIP;
    copy_wstr(nid.szTip, 128, h->tip);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void tray_remove(SarabHost *h) {
    if (!h->tray_added || !h->observer) {
        return;
    }
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = h->observer;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    h->tray_added = 0;
}

static int autostart_enabled(void) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &k) !=
        ERROR_SUCCESS) {
        return 0;
    }
    wchar_t buf[1024];
    DWORD sz = sizeof(buf);
    DWORD type = 0;
    LONG r = RegQueryValueExW(k, L"Sarab", NULL, &type, (LPBYTE)buf, &sz);
    RegCloseKey(k);
    return r == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ);
}

static void autostart_toggle(void) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, NULL, 0,
                        KEY_SET_VALUE | KEY_QUERY_VALUE, NULL, &k, NULL) != ERROR_SUCCESS) {
        return;
    }
    if (autostart_enabled()) {
        RegDeleteValueW(k, L"Sarab");
    } else {
        wchar_t exe[MAX_PATH];
        DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            wchar_t val[MAX_PATH + 8];
            val[0] = L'"';
            copy_wstr(val + 1, MAX_PATH + 6, exe);
            size_t l = wcslen(val);
            val[l] = L'"';
            val[l + 1] = 0;
            RegSetValueExW(k, L"Sarab", 0, REG_SZ, (const BYTE *)val, (DWORD)((wcslen(val) + 1) * sizeof(wchar_t)));
        }
    }
    RegCloseKey(k);
}

static int open_manager(SarabHost *h) {
    (void)h;
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return 0;
    }
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (!slash) {
        return 0;
    }
    slash[1] = 0;
    wchar_t dir[MAX_PATH];
    copy_wstr(dir, MAX_PATH, exe);
    wchar_t mgr[MAX_PATH];
    if (wcslen(dir) + 24 >= MAX_PATH) {
        return 0;
    }
    wcscpy(mgr, dir);
    wcscat(mgr, L"sarab-manager.exe");
    if (GetFileAttributesW(mgr) == INVALID_FILE_ATTRIBUTES) {
        return 0;
    }
    HINSTANCE r = ShellExecuteW(NULL, L"open", mgr, NULL, dir, SW_SHOWNORMAL);
    return ((INT_PTR)r > 32) ? 1 : 0;
}

static void show_tray_menu(SarabHost *h) {
    HMENU m = CreatePopupMenu();
    if (!m) {
        return;
    }
    POINT pt;
    GetCursorPos(&pt);
    AppendMenuW(m, MF_STRING | MF_DISABLED, 0, h->tip[0] ? h->tip : L"Sarab");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, SARAB_CMD_NEXT, L"Next wallpaper");
    AppendMenuW(m, MF_STRING | (h->user_paused ? MF_CHECKED : MF_UNCHECKED), SARAB_CMD_PAUSE, L"Pause wallpaper");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, SARAB_CMD_OPEN, L"Open Sarab library...");
    AppendMenuW(m, MF_STRING | (autostart_enabled() ? MF_CHECKED : MF_UNCHECKED), SARAB_CMD_AUTOSTART,
                L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, SARAB_CMD_EXIT, L"Exit Sarab");
    SetMenuDefaultItem(m, SARAB_CMD_OPEN, FALSE);
    SetForegroundWindow(h->observer);
    TrackPopupMenuEx(m, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, h->observer, NULL);
    PostMessageW(h->observer, WM_NULL, 0, 0);
    DestroyMenu(m);
}

// ---------------------------------------------------------------------------
// Observer window
// ---------------------------------------------------------------------------

static LRESULT CALLBACK sarab_observer_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SarabHost *h = (SarabHost *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (!h) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (h->msg_taskbar_created != 0 && msg == h->msg_taskbar_created) {
        // Explorer restarted: old WorkerW/Progman windows are gone.
        h->tray_added = 0;
        tray_add(h);
        h->need_reembed = 1;
        set_event(h, SARAB_EV_REEMBED);
        return 0;
    }
    switch (msg) {
    case SARAB_WM_TRAY: {
        UINT ev = LOWORD((DWORD_PTR)lp);
        if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
            show_tray_menu(h);
        } else if (ev == WM_LBUTTONDBLCLK) {
            open_manager(h);
        }
        return 0;
    }
    case WM_COMMAND: {
        UINT id = LOWORD((DWORD_PTR)wp);
        switch (id) {
        case SARAB_CMD_OPEN:
            open_manager(h);
            break;
        case SARAB_CMD_NEXT:
            set_event(h, SARAB_EV_NEXT);
            break;
        case SARAB_CMD_PAUSE:
            set_event(h, SARAB_EV_TOGGLE_PAUSE);
            break;
        case SARAB_CMD_EXIT:
            set_event(h, SARAB_EV_QUIT);
            break;
        case SARAB_CMD_AUTOSTART:
            autostart_toggle();
            break;
        default:
            break;
        }
        return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        set_event(h, SARAB_EV_MONITORS | SARAB_EV_REEMBED);
        h->need_reembed = 1;
        return 0;
    case WM_POWERBROADCAST:
        refresh_state(h);
        return TRUE;
    case WM_WTSSESSION_CHANGE:
        if (wp == WTS_SESSION_LOCK || wp == WTS_SESSION_LOGOFF) {
            h->session_locked = 1;
        } else if (wp == WTS_SESSION_UNLOCK) {
            h->session_locked = 0;
        }
        set_event(h, SARAB_EV_REPAINT);
        return 0;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (wp) {
            h->quit = 1;
            set_event(h, SARAB_EV_QUIT);
        }
        return 0;
    case WM_CLOSE:
        h->quit = 1;
        set_event(h, SARAB_EV_QUIT);
        return 0;
    case WM_DESTROY:
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static int register_classes(HINSTANCE inst) {
    if (g_classes_registered) {
        return 1;
    }
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = sarab_observer_proc;
    wc.hInstance = inst;
    wc.lpszClassName = SARAB_OBSERVER_CLASS;
    if (!RegisterClassExW(&wc)) {
        return 0;
    }
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = sarab_wall_proc;
    wc.hInstance = inst;
    wc.lpszClassName = SARAB_WALL_CLASS;
    if (!RegisterClassExW(&wc)) {
        return 0;
    }
    g_classes_registered = 1;
    return 1;
}

// ---------------------------------------------------------------------------
// Exported C ABI (see host.blood for the Blood-side declarations)
// ---------------------------------------------------------------------------

__declspec(dllexport) int64_t sarab_host_create(void) {
    // Per-monitor V2 DPI awareness before any window exists, so monitor rects
    // are physical pixels.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HANDLE mutex = CreateMutexW(NULL, TRUE, SARAB_MUTEX_NAME);
    if (!mutex) {
        return 0;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;
    }

    HINSTANCE inst = GetModuleHandleW(NULL);
    if (!register_classes(inst)) {
        CloseHandle(mutex);
        return 0;
    }
    SarabHost *h = (SarabHost *)calloc(1, sizeof(SarabHost));
    if (!h) {
        CloseHandle(mutex);
        return 0;
    }
    h->inst = inst;
    h->mutex = mutex;
    h->msg_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    h->icon = make_icon();
    copy_wstr(h->tip, 128, L"Sarab");

    h->observer = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, SARAB_OBSERVER_CLASS, L"Sarab", WS_OVERLAPPED, 0,
                                  0, 0, 0, NULL, NULL, inst, h);
    if (!h->observer) {
        if (h->icon) {
            DestroyIcon(h->icon);
        }
        CloseHandle(mutex);
        free(h);
        return 0;
    }

    if (WTSRegisterSessionNotification(h->observer, NOTIFY_FOR_THIS_SESSION)) {
        h->session_notified = 1;
    }
    recount_monitors(h);
    timeBeginPeriod(1);
    refresh_state(h);
    tray_add(h);
    embed(h);
    InterlockedIncrement(&g_host_count);
    return (int64_t)(intptr_t)h;
}

__declspec(dllexport) void sarab_host_destroy(int64_t handle) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h) {
        return;
    }
    sarab_video_destroy_internal(h);
    destroy_wall_windows(h);
    paint_desktop_refresh(h);
    tray_remove(h);
    if (h->session_notified && h->observer) {
        WTSUnRegisterSessionNotification(h->observer);
    }
    if (h->observer) {
        DestroyWindow(h->observer);
        h->observer = NULL;
    }
    if (h->icon) {
        DestroyIcon(h->icon);
        h->icon = NULL;
    }
    timeEndPeriod(1);
    if (h->mutex) {
        ReleaseMutex(h->mutex);
        CloseHandle(h->mutex);
    }
    InterlockedDecrement(&g_host_count);
    free(h);
}

static void pump_messages(SarabHost *h) {
    MSG msg;
    int guard = 0;
    while (guard < 256 && PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        guard++;
        if (msg.message == WM_QUIT) {
            h->quit = 1;
            set_event(h, SARAB_EV_QUIT);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

static void settle(SarabHost *h) {
    ULONGLONG now = GetTickCount64();
    if (now - h->state_checked_ms >= 80u) {
        h->state_checked_ms = now;
        refresh_state(h);
    }
    check_embed_alive(h);
    if (h->need_reembed && !h->quit) {
        if (embed(h)) {
            set_event(h, SARAB_EV_REEMBED);
        }
    }
}

__declspec(dllexport) uint32_t sarab_host_poll(int64_t handle, uint32_t timeout_ms) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h) {
        return SARAB_EV_QUIT;
    }
    pump_messages(h);
    settle(h);
    if (h->events == 0u && timeout_ms > 0u && !h->quit) {
        MsgWaitForMultipleObjectsEx(0, NULL, timeout_ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        pump_messages(h);
        settle(h);
    }
    uint32_t ev = h->events;
    h->events = 0;
    return ev;
}

__declspec(dllexport) uint32_t sarab_host_monitor_count(int64_t handle) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h) {
        return 0;
    }
    recount_monitors(h);
    h->pause_flags = current_pause_flags(h);
    return (uint32_t)h->mon_count;
}

// Writes [x, y, w, h] in physical virtual-screen pixels to out[0..4].
__declspec(dllexport) int32_t sarab_host_monitor_rect(int64_t handle, uint32_t index, int32_t *out) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h || !out) {
        return 0;
    }
    recount_monitors(h);
    if (index >= (uint32_t)h->mon_count) {
        return 0;
    }
    RECT r = h->mons[index].rect;
    out[0] = r.left;
    out[1] = r.top;
    out[2] = r.right - r.left;
    out[3] = r.bottom - r.top;
    return 1;
}

__declspec(dllexport) int32_t sarab_host_monitor_primary(int64_t handle, uint32_t index) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h) {
        return 0;
    }
    recount_monitors(h);
    if (index >= (uint32_t)h->mon_count) {
        return 0;
    }
    return h->mons[index].primary;
}

// Increments whenever the monitor layout changes (including at first query).
__declspec(dllexport) uint32_t sarab_host_monitor_generation(int64_t handle) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h) {
        return 0;
    }
    recount_monitors(h);
    return h->mon_gen;
}

int sarab_host_ensure_embed(SarabHost *h) {
    if (!h) {
        return 0;
    }
    if (h->need_reembed || h->embed_mode == SARAB_EMBED_PENDING || h->mon_count <= 0 ||
        !h->mons[0].hwnd || !IsWindow(h->mons[0].hwnd)) {
        if (!embed(h)) {
            return 0;
        }
    }
    return (h->mon_count > 0 && h->mons[0].hwnd && IsWindow(h->mons[0].hwnd)) ? 1 : 0;
}

// Draw a packed 0x00RRGGBB (BGRA in memory) frame stretched over monitor `monitor`.
__declspec(dllexport) int32_t sarab_host_present(int64_t handle, uint32_t monitor, const uint32_t *pixels, int32_t w,
                                                 int32_t height) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h || !pixels || w <= 0 || height <= 0) {
        return 0;
    }
    if (h->need_reembed || h->embed_mode == SARAB_EMBED_PENDING || monitor >= (uint32_t)h->mon_count ||
        !h->mons[monitor].hwnd || !IsWindow(h->mons[monitor].hwnd)) {
        if (!embed(h)) {
            h->pause_flags = current_pause_flags(h);
            return 0;
        }
        h->pause_flags = current_pause_flags(h);
        if (monitor >= (uint32_t)h->mon_count || !h->mons[monitor].hwnd) {
            return 0;
        }
    }
    HWND hwnd = h->mons[monitor].hwnd;
    RECT rc;
    if (!GetClientRect(hwnd, &rc)) {
        return 0;
    }
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) {
        return 0;
    }
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(hwnd);
    if (!dc) {
        return 0;
    }
    SetStretchBltMode(dc, COLORONCOLOR);
    int ok = StretchDIBits(dc, 0, 0, cw, ch, 0, 0, w, height, pixels, &bmi, DIB_RGB_COLORS, SRCCOPY);
    ReleaseDC(hwnd, dc);
    return ok > 0 ? 1 : 0;
}

__declspec(dllexport) uint32_t sarab_host_pause_flags(int64_t handle) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h) {
        return 0;
    }
    ULONGLONG now = GetTickCount64();
    if (now - h->state_checked_ms >= 80u) {
        h->state_checked_ms = now;
        refresh_state(h);
    }
    return h->pause_flags;
}

__declspec(dllexport) int32_t sarab_host_set_user_paused(int64_t handle, int32_t paused) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h) {
        return 0;
    }
    h->user_paused = paused ? 1 : 0;
    return h->user_paused;
}

// tip is UTF-8 bytes; copied into the icon tooltip.
__declspec(dllexport) int32_t sarab_host_set_tray(int64_t handle, const uint8_t *tip, uint64_t tip_len,
                                                  int32_t user_paused, uint32_t pause_flags) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h) {
        return 0;
    }
    h->user_paused = user_paused ? 1 : 0;
    h->pause_flags = pause_flags;
    wchar_t wbuf[128];
    wbuf[0] = 0;
    if (tip && tip_len > 0) {
        int n = MultiByteToWideChar(CP_UTF8, 0, (const char *)tip, (int)tip_len, wbuf, 127);
        if (n < 0) {
            n = 0;
        }
        wbuf[n] = 0;
    }
    copy_wstr(h->tip, 128, wbuf[0] ? wbuf : L"Sarab");
    tray_set_tip(h);
    return 1;
}

// Writes the embed mode key ("pending", "raised", "classic", "worker") into buf (NUL terminated).
__declspec(dllexport) int32_t sarab_host_embed_mode(int64_t handle, uint8_t *buf, uint64_t buf_len) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h || !buf || buf_len == 0) {
        return 0;
    }
    const char *mode = "pending";
    switch (h->embed_mode) {
    case SARAB_EMBED_RAISED:
        mode = "raised";
        break;
    case SARAB_EMBED_CLASSIC:
        mode = "classic";
        break;
    case SARAB_EMBED_WORKER:
        mode = "worker";
        break;
    default:
        mode = "pending";
        break;
    }
    size_t n = strlen(mode);
    if (n + 1 > buf_len) {
        n = buf_len - 1;
    }
    memcpy(buf, mode, n);
    buf[n] = 0;
    return (int32_t)n;
}

__declspec(dllexport) int32_t sarab_host_open_manager(int64_t handle) {
    return open_manager((SarabHost *)(intptr_t)handle);
}

// Forces a fresh embed attempt; returns 1 when a desktop parent was found.
__declspec(dllexport) int32_t sarab_host_reembed(int64_t handle) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h) {
        return 0;
    }
    return embed(h);
}

__declspec(dllexport) uint64_t sarab_host_memory_bytes(int64_t handle) {
    (void)handle;
    PROCESS_MEMORY_COUNTERS_EX pmc;
    memset(&pmc, 0, sizeof(pmc));
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof(pmc))) {
        return (uint64_t)pmc.WorkingSetSize;
    }
    return 0u;
}

__declspec(dllexport) uint64_t sarab_host_private_bytes(int64_t handle) {
    (void)handle;
    PROCESS_MEMORY_COUNTERS_EX pmc;
    memset(&pmc, 0, sizeof(pmc));
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof(pmc))) {
        return (uint64_t)pmc.PrivateUsage;
    }
    return 0u;
}

__declspec(dllexport) uint64_t sarab_host_unix_time(int64_t handle) {
    (void)handle;
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    // 100ns ticks since 1601-01-01; 11644473600 seconds to Unix epoch.
    return (uint64_t)((u.QuadPart - 116444736000000000ULL) / 10000000ULL);
}

__declspec(dllexport) uint32_t sarab_host_pid(int64_t handle) {
    (void)handle;
    return (uint32_t)GetCurrentProcessId();
}

// Text diagnostics for `--probe` and bug reports: hierarchy, mode, windows.
__declspec(dllexport) int32_t sarab_host_probe_info(int64_t handle, uint8_t *buf, uint64_t buf_len) {
    SarabHost *h = (SarabHost *)(intptr_t)handle;
    if (!h || !buf || buf_len == 0) {
        return 0;
    }
    HWND progman = FindWindowW(L"Progman", NULL);
    HWND defview_direct = progman ? FindWindowExW(progman, NULL, L"SHELLDLL_DefView", NULL) : NULL;
    HWND worker_child = progman ? FindWindowExW(progman, NULL, L"WorkerW", NULL) : NULL;
    FindCtx fc;
    fc.hwnd = NULL;
    EnumWindows(find_defview_owner_proc, (LPARAM)&fc);
    HWND worker_top = fc.hwnd ? FindWindowExW(NULL, fc.hwnd, L"WorkerW", NULL) : NULL;
    const char *mode = "pending";
    if (h->embed_mode == SARAB_EMBED_RAISED) {
        mode = "raised";
    } else if (h->embed_mode == SARAB_EMBED_CLASSIC) {
        mode = "classic";
    } else if (h->embed_mode == SARAB_EMBED_WORKER) {
        mode = "worker";
    }
    char parent_cls[64];
    parent_cls[0] = 0;
    if (h->parent) {
        wchar_t wc[64];
        if (GetClassNameW(h->parent, wc, 64) > 0) {
            WideCharToMultiByte(CP_UTF8, 0, wc, -1, parent_cls, sizeof(parent_cls), NULL, NULL);
        }
    }
    char owner_cls[64];
    owner_cls[0] = 0;
    if (fc.hwnd) {
        wchar_t wc[64];
        if (GetClassNameW(fc.hwnd, wc, 64) > 0) {
            WideCharToMultiByte(CP_UTF8, 0, wc, -1, owner_cls, sizeof(owner_cls), NULL, NULL);
        }
    }
    int n = snprintf((char *)buf, (size_t)buf_len,
                     "mode=%s parent_class=%s progman=0x%llx progman_exstyle=0x%llx defview_in_progman=%d "
                     "workerw_in_progman=%d workerw_top_sibling=%d defview_owner_class=%s monitors=%d gen=%u",
                     mode, parent_cls, (unsigned long long)(uintptr_t)progman,
                     (unsigned long long)(progman ? GetWindowLongPtrW(progman, GWL_EXSTYLE) : 0), defview_direct ? 1 : 0,
                     worker_child ? 1 : 0, worker_top ? 1 : 0, owner_cls, h->mon_count, (unsigned)h->mon_gen);
    if (n < 0) {
        n = 0;
    }
    if ((size_t)n >= (size_t)buf_len) {
        n = (int)buf_len - 1;
    }
    buf[n] = 0;
    return (int32_t)n;
}

// Run a console command quietly (no flashing window) with a 15s cap and capture stdout.
__declspec(dllexport) int32_t sarab_capture_quiet(
    const uint8_t *cmd_utf8, uint64_t cmd_len,
    uint8_t *out_buf, uint64_t out_cap) {
    if (!cmd_utf8 || cmd_len == 0 || !out_buf || out_cap == 0) {
        return -1;
    }
    int wlen = MultiByteToWideChar(CP_UTF8, 0, (const char *)cmd_utf8, (int)cmd_len, NULL, 0);
    if (wlen <= 0) {
        return -1;
    }
    wchar_t *wcmd = (wchar_t *)calloc((size_t)wlen + 1u, sizeof(wchar_t));
    if (!wcmd) {
        return -1;
    }
    MultiByteToWideChar(CP_UTF8, 0, (const char *)cmd_utf8, (int)cmd_len, wcmd, wlen);
    wcmd[wlen] = 0;

    SECURITY_ATTRIBUTES sa;
    memset(&sa, 0, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE rd = NULL, wr = NULL;
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        free(wcmd);
        return -1;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));
    BOOL ok = CreateProcessW(NULL, wcmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(wr);
    free(wcmd);
    if (!ok) {
        CloseHandle(rd);
        return -1;
    }

    uint64_t total = 0;
    ULONGLONG start_ms = GetTickCount64();
    for (;;) {
        DWORD avail = 0;
        if (PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && avail > 0) {
            DWORD to_read = (avail < (DWORD)(out_cap - total)) ? avail : (DWORD)(out_cap - total);
            if (to_read == 0) {
                BYTE drain[256];
                DWORD got = 0;
                if (!ReadFile(rd, drain, sizeof(drain), &got, NULL) || got == 0) break;
            } else {
                DWORD got = 0;
                if (!ReadFile(rd, out_buf + total, to_read, &got, NULL) || got == 0) break;
                total += (uint64_t)got;
            }
            continue;
        }
        DWORD wait = WaitForSingleObject(pi.hProcess, 40);
        if (wait == WAIT_OBJECT_0) {
            DWORD got = 0;
            while (total < out_cap && ReadFile(rd, out_buf + total, (DWORD)(out_cap - total), &got, NULL) && got > 0) {
                total += (uint64_t)got;
            }
            break;
        }
        if (GetTickCount64() - start_ms > 15000ULL) {
            TerminateProcess(pi.hProcess, 1);
            CloseHandle(rd);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return -1;
        }
    }
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(rd);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (exit_code != 0) {
        return -1;
    }
    return (int32_t)total;
}
