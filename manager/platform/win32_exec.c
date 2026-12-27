// Native Win32 hidden process launcher & PID lifecycle helpers for Sarab Manager.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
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

