// Win32 FFI bridge for the countdown timer app.
// All functions return 0 on success, or a Win32 error code on failure
// (ct_list_windows returns the number of bytes written, or a negative error).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <dwmapi.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CT_MAX_PROCS 1024
#define CT_MAX_LINE 4096
#define CT_NAME_CHARS 260
#define CT_TITLE_CHARS 300

typedef struct {
    DWORD pid;
    char name[CT_NAME_CHARS * 4];
    char title[CT_TITLE_CHARS * 4];
} CtWindowProc;

static int ct_is_shell_class(const wchar_t *cls) {
    return wcscmp(cls, L"Progman") == 0 ||
           wcscmp(cls, L"WorkerW") == 0 ||
           wcscmp(cls, L"Shell_TrayWnd") == 0 ||
           wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
           wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0;
}

// Copies at most max_wchars wide chars from src into dst as NUL-terminated UTF-8.
static int ct_utf8(const wchar_t *src, int max_wchars, char *dst, int cap) {
    if (cap <= 0) return 0;
    if (cap == 1) {
        dst[0] = '\0';
        return 0;
    }
    int wlen = (int)wcslen(src);
    if (wlen > max_wchars) wlen = max_wchars;
    int n = WideCharToMultiByte(CP_UTF8, 0, src, wlen, dst, cap - 1, NULL, NULL);
    if (n < 0) n = 0;
    dst[n] = '\0';
    return n;
}

static void ct_sanitize(char *s) {
    for (char *p = s; *p; p++) {
        if (*p == '\t' || *p == '\r' || *p == '\n') *p = ' ';
    }
}

static void ct_trim(char *s) {
    char *start = s;
    while (*start == ' ' || *start == '\t') start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = '\0';
    }
}

static int ct_find_proc(CtWindowProc *items, int count, DWORD pid) {
    for (int i = 0; i < count; i++) {
        if (items[i].pid == pid) return i;
    }
    return -1;
}

static void ct_process_name(DWORD pid, char *out, int cap) {
    out[0] = '\0';
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) {
        snprintf(out, (size_t)cap, "未知进程");
        return;
    }
    wchar_t full[1024];
    DWORD len = 1024;
    char utf8[CT_NAME_CHARS * 4];
    if (QueryFullProcessImageNameW(h, 0, full, &len)) {
        wchar_t *base = full;
        for (wchar_t *p = full; *p; p++) {
            if (*p == L'\\' || *p == L'/') base = p + 1;
        }
        ct_utf8(base, CT_NAME_CHARS - 1, utf8, (int)sizeof(utf8));
        snprintf(out, (size_t)cap, "%s", utf8);
    } else {
        snprintf(out, (size_t)cap, "未知进程");
    }
    CloseHandle(h);
}

typedef struct {
    CtWindowProc *items;
    int count;
    DWORD self_pid;
} CtEnumCtx;

static BOOL CALLBACK ct_enum_proc(HWND hwnd, LPARAM lp) {
    CtEnumCtx *ctx = (CtEnumCtx *)lp;
    if (ctx->count >= CT_MAX_PROCS) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;

    int cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) {
        return TRUE;
    }

    wchar_t cls[128];
    if (GetClassNameW(hwnd, cls, 128) > 0 && ct_is_shell_class(cls)) return TRUE;

    wchar_t title_w[1024];
    int title_len = GetWindowTextW(hwnd, title_w, 1024);
    if (title_len <= 0) return TRUE;

    RECT rc;
    if (!GetWindowRect(hwnd, &rc)) return TRUE;
    if (rc.right - rc.left < 8 || rc.bottom - rc.top < 8) return TRUE;
    // Minimized windows sit at (-32000, -32000) but still belong to an open app.
    // Non-minimized windows must intersect the virtual screen so secondary monitors
    // to the left of / above the primary are honored.
    if (!IsIconic(hwnd)) {
        RECT vs;
        vs.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
        vs.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        vs.right = vs.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        vs.bottom = vs.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
        RECT inter;
        if (!IntersectRect(&inter, &rc, &vs)) return TRUE;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == ctx->self_pid) return TRUE;
    if (ct_find_proc(ctx->items, ctx->count, pid) >= 0) return TRUE;

    CtWindowProc *item = &ctx->items[ctx->count];
    item->pid = pid;
    ct_process_name(pid, item->name, (int)sizeof(item->name));
    ct_utf8(title_w, CT_TITLE_CHARS - 1, item->title, (int)sizeof(item->title));
    ct_sanitize(item->name);
    ct_sanitize(item->title);
    ct_trim(item->name);
    ct_trim(item->title);
    if (item->name[0] == '\0') snprintf(item->name, sizeof(item->name), "未知进程");
    if (item->title[0] == '\0') snprintf(item->title, sizeof(item->title), "(无标题窗口)");
    ctx->count++;
    return TRUE;
}

static int ct_cmp_proc(const void *a, const void *b) {
    const CtWindowProc *pa = (const CtWindowProc *)a;
    const CtWindowProc *pb = (const CtWindowProc *)b;
    int c = _stricmp(pa->name, pb->name);
    if (c != 0) return c;
    if (pa->pid < pb->pid) return -1;
    if (pa->pid > pb->pid) return 1;
    return 0;
}

// Writes UTF-8 lines "pid\tname\ttitle\n" into buf. Returns bytes written (>= 0).
int ct_list_windows(char *buf, size_t cap) {
    if (!buf || cap == 0) return 0;
    buf[0] = '\0';
    CtWindowProc *items = (CtWindowProc *)calloc(CT_MAX_PROCS, sizeof(CtWindowProc));
    if (!items) return -(int)ERROR_OUTOFMEMORY;

    CtEnumCtx ctx;
    ctx.items = items;
    ctx.count = 0;
    ctx.self_pid = GetCurrentProcessId();
    EnumWindows(ct_enum_proc, (LPARAM)&ctx);
    qsort(items, (size_t)ctx.count, sizeof(CtWindowProc), ct_cmp_proc);

    size_t used = 0;
    for (int i = 0; i < ctx.count; i++) {
        char line[CT_MAX_LINE];
        int n = snprintf(line, sizeof(line), "%lu\t%s\t%s\n",
                         (unsigned long)items[i].pid, items[i].name, items[i].title);
        if (n <= 0) continue;
        size_t need = (size_t)n;
        if (need >= sizeof(line)) need = sizeof(line) - 1;
        if (used + need + 1 > cap) break;
        memcpy(buf + used, line, need);
        used += need;
    }
    buf[used] = '\0';
    free(items);
    return (int)used;
}

// Terminates pid and all of its descendants (children first). Returns 0 on success.
int ct_close_process_tree(DWORD pid) {
    if (pid == 0) return ERROR_INVALID_PARAMETER;
    if (pid == GetCurrentProcessId()) return ERROR_ACCESS_DENIED;

    typedef struct { DWORD pid; DWORD ppid; } ProcPair;
    const int max_pairs = 4096;
    ProcPair *pairs = (ProcPair *)calloc((size_t)max_pairs, sizeof(ProcPair));
    if (!pairs) return ERROR_OUTOFMEMORY;
    int pair_count = 0;

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        int err = (int)GetLastError();
        free(pairs);
        return err;
    }
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pair_count < max_pairs) {
                pairs[pair_count].pid = pe.th32ProcessID;
                pairs[pair_count].ppid = pe.th32ParentProcessID;
                pair_count++;
            }
            pe.dwSize = sizeof(pe);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    // Build target set in BFS order: root first, then descendants.
    DWORD *targets = (DWORD *)calloc((size_t)(pair_count + 1), sizeof(DWORD));
    if (!targets) {
        free(pairs);
        return ERROR_OUTOFMEMORY;
    }
    int target_count = 0;
    targets[target_count++] = pid;
    for (int i = 0; i < target_count; i++) {
        DWORD parent = targets[i];
        for (int j = 0; j < pair_count; j++) {
            DWORD child = pairs[j].pid;
            if (child == 0 || child == parent) continue;
            if (pairs[j].ppid != parent) continue;
            int seen = 0;
            for (int k = 0; k < target_count; k++) {
                if (targets[k] == child) { seen = 1; break; }
            }
            if (!seen) targets[target_count++] = child;
        }
    }

    int first_err = 0;
    int found_root = 0;
    // Terminate children first, root last.
    for (int i = target_count - 1; i >= 0; i--) {
        DWORD target = targets[i];
        if (target == GetCurrentProcessId()) continue;
        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, target);
        if (!h) {
            int err = (int)GetLastError();
            if (err == ERROR_INVALID_PARAMETER) {
                // Process already exited. If this was the root, treat as closed.
                if (i == 0) found_root = 1;
                continue;
            }
            if (first_err == 0) first_err = err;
            continue;
        }
        if (i == 0) found_root = 1;
        if (!TerminateProcess(h, 1)) {
            int err = (int)GetLastError();
            if (err != ERROR_ACCESS_DENIED || first_err == 0) {
                if (first_err == 0) first_err = err;
            }
        } else {
            WaitForSingleObject(h, 300);
        }
        CloseHandle(h);
    }

    free(targets);
    free(pairs);
    if (!found_root && first_err == 0) {
        // Root does not exist anymore: consider it already closed.
        return 0;
    }
    return first_err;
}

static int ct_enable_shutdown_privilege(void) {
    HANDLE token = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        return (int)GetLastError();
    }
    LUID luid;
    if (!LookupPrivilegeValueW(NULL, SE_SHUTDOWN_NAME, &luid)) {
        int err = (int)GetLastError();
        CloseHandle(token);
        return err;
    }
    TOKEN_PRIVILEGES tp;
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    SetLastError(ERROR_SUCCESS);
    BOOL ok = AdjustTokenPrivileges(token, FALSE, &tp, sizeof(tp), NULL, NULL);
    int err = (int)GetLastError();
    CloseHandle(token);
    if (!ok) return err != 0 ? err : ERROR_ACCESS_DENIED;
    if (err == ERROR_NOT_ALL_ASSIGNED) return err;
    return 0;
}

// Requests a full shutdown and power-off. Returns 0 on success.
int ct_shutdown(void) {
    int err = ct_enable_shutdown_privilege();
    if (err != 0) return err;
    if (!ExitWindowsEx(EWX_POWEROFF | EWX_FORCEIFHUNG,
                       SHTDN_REASON_MAJOR_APPLICATION | SHTDN_REASON_MINOR_OTHER | SHTDN_REASON_FLAG_PLANNED)) {
        int e = (int)GetLastError();
        return e != 0 ? e : ERROR_ACCESS_DENIED;
    }
    return 0;
}

// Locks the current workstation. Returns 0 on success.
int ct_lock_workstation(void) {
    if (!LockWorkStation()) {
        int err = (int)GetLastError();
        return err != 0 ? err : ERROR_ACCESS_DENIED;
    }
    return 0;
}
