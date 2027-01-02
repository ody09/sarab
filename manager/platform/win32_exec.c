// Native Win32 hidden process launcher & PID lifecycle helpers for Sarab Manager.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <stdint.h>
#include <stdlib.h>
#include <wchar.h>

static wchar_t *append_argument(wchar_t *out, const wchar_t *arg) {
    *out++ = L'"';
    while (*arg) {
        const wchar_t *start = arg;
        while (*arg == L'\\') arg++;
        size_t slashes = (size_t)(arg - start);
        // Escape backslashes before a literal quote or before the closing quote.
        if (*arg == L'"' || !*arg) slashes *= 2;
        while (slashes > 0) {
            *out++ = L'\\';
            slashes--;
        }
        if (*arg == L'"') *out++ = L'\\';
        if (*arg) *out++ = *arg++;
    }
    *out++ = L'"';
    return out;
}

// Arguments are UTF-8 strings, each terminated by one NUL, including argv[0].
__declspec(dllexport) uint64_t sarab_mgr_spawn_quiet(const uint8_t *argv, uint64_t length) {
    if (!argv || length < 2 || length > 32767 || !argv[0] || argv[length - 1]) return 0;
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)argv, (int)length, NULL, 0);
    if (!size) return 0;

    wchar_t *args = calloc((size_t)size, sizeof(wchar_t));
    wchar_t *command = calloc((size_t)size * 3u + 1u, sizeof(wchar_t));
    DWORD pid = 0;
    if (!args || !command ||
        !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)argv, (int)length, args, size)) goto done;

    wchar_t *out = command;
    for (const wchar_t *arg = args; arg < args + size; arg += wcslen(arg) + 1u) {
        if (arg != args) *out++ = L' ';
        out = append_argument(out, arg);
    }

    const wchar_t *program = args;
    wchar_t powershell[MAX_PATH];
    if (wcscmp(program, L"powershell.exe") == 0) {
        const wchar_t suffix[] = L"\\WindowsPowerShell\\v1.0\\powershell.exe";
        UINT prefix = GetSystemDirectoryW(powershell, MAX_PATH);
        if (!prefix || prefix + _countof(suffix) > MAX_PATH) goto done;
        wmemcpy(powershell + prefix, suffix, _countof(suffix));
        program = powershell;
    }

    STARTUPINFOW si = {0};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi = {0};
    if (CreateProcessW(program, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        pid = pi.dwProcessId;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }

done:
    free(command);
    free(args);
    return pid;
}

__declspec(dllexport) int32_t sarab_mgr_kill_pid(uint64_t pid) {
    if (pid == 0 || pid > UINT32_MAX) return 0;
    HANDLE hp = OpenProcess(PROCESS_TERMINATE, FALSE, (DWORD)pid);
    if (!hp) return 0;
    BOOL ok = TerminateProcess(hp, 1);
    CloseHandle(hp);
    return ok ? 1 : 0;
}

static int utf8_to_wide(const uint8_t *utf8, uint64_t length, wchar_t *out, int out_cap) {
    if (!utf8 || length == 0 || length > 32767 || !out || out_cap <= 0) return 0;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)utf8, (int)length, out, out_cap);
    if (n > 0 && n < out_cap) {
        out[n] = 0;
        return n;
    }
    return 0;
}

// Reads the HKCU Run value written by both the worker tray menu and this manager.
__declspec(dllexport) int32_t sarab_mgr_autostart_get(void) {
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
    return (r == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) ? 1 : 0;
}

// Enables by writing the quoted absolute path of the worker exe to HKCU Run\Sarab; disables by deleting it.
__declspec(dllexport) int32_t sarab_mgr_autostart_set(int32_t enabled, const uint8_t *exe_utf8, uint64_t length) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, NULL, 0,
                        KEY_SET_VALUE | KEY_QUERY_VALUE, NULL, &k, NULL) != ERROR_SUCCESS) {
        return 0;
    }
    int32_t ok = 0;
    if (!enabled) {
        LONG r = RegDeleteValueW(k, L"Sarab");
        ok = (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND) ? 1 : 0;
    } else {
        wchar_t raw[1024];
        wchar_t full[1024];
        if (utf8_to_wide(exe_utf8, length, raw, (int)(sizeof(raw) / sizeof(raw[0])))) {
            DWORD fn = GetFullPathNameW(raw, (DWORD)(sizeof(full) / sizeof(full[0])) - 2, full, NULL);
            if (fn > 0 && fn + 2 < (DWORD)(sizeof(full) / sizeof(full[0]))) {
                wchar_t val[1030];
                val[0] = L'"';
                wcscpy(val + 1, full);
                size_t l = wcslen(val);
                val[l] = L'"';
                val[l + 1] = 0;
                LONG r = RegSetValueExW(k, L"Sarab", 0, REG_SZ, (const BYTE *)val,
                                        (DWORD)((wcslen(val) + 1) * sizeof(wchar_t)));
                ok = (r == ERROR_SUCCESS) ? 1 : 0;
            }
        }
    }
    RegCloseKey(k);
    return ok;
}

__declspec(dllexport) int32_t sarab_mgr_open_url(const uint8_t *url_utf8, uint64_t length) {
    wchar_t url[2048];
    if (!utf8_to_wide(url_utf8, length, url, (int)(sizeof(url) / sizeof(url[0])))) return 0;
    HINSTANCE r = ShellExecuteW(NULL, L"open", url, NULL, NULL, SW_SHOWNORMAL);
    return ((INT_PTR)r > 32) ? 1 : 0;
}

