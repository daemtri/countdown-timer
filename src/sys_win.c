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

// ---------------------------------------------------------------------------
// Mouse window picker: a temporary topmost overlay lets the user click any
// visible window to choose its process. Returns bytes written to buf
// ("pid\tname\ttitle\n"), 0 when cancelled, or a negative Win32 error code.
// ---------------------------------------------------------------------------

#define CT_PICK_CLASS L"CountdownTimerWindowPicker"
#define CT_PICK_DIM_CLASS L"CountdownTimerWindowPickerDim"
#define CT_PICK_VISUAL_CLASS L"CountdownTimerWindowPickerVisual"
#define CT_PICK_KEY RGB(255, 0, 255)
#define CT_PICK_MAX_HIDDEN 16

typedef struct {
    HWND overlay; // catcher: nearly invisible layered window that receives mouse input
    HWND dimmer;
    HWND visual;
    HWND target;
    RECT target_rect;
    int has_target;
    HWND hidden[CT_PICK_MAX_HIDDEN];
    int hidden_count;
    int result; // 1 = picked, 2 = cancelled
    int loop_started;
    DWORD picked_pid;
    wchar_t picked_title[CT_TITLE_CHARS];
    wchar_t target_title[CT_TITLE_CHARS];
    HBRUSH key_brush;
    HBRUSH border_brush;
    HBRUSH panel_brush;
    HFONT font_big;
    HFONT font_small;
    int vx, vy, vw, vh;
} CtPicker;

static CtPicker g_pick;

static HWND ct_pick_target_at(POINT pt, HWND overlay) {
    HWND h = GetTopWindow(NULL);
    while (h) {
        HWND next = GetWindow(h, GW_HWNDNEXT);
        if (h != overlay) {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            if (pid != 0 && pid != GetCurrentProcessId() && IsWindowVisible(h)) {
                int ok = 1;
                int cloaked = 0;
                if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) {
                    ok = 0;
                }
                if (ok) {
                    wchar_t cls[128];
                    if (GetClassNameW(h, cls, 128) > 0 && ct_is_shell_class(cls)) ok = 0;
                }
                if (ok) {
                    wchar_t title[4];
                    if (GetWindowTextW(h, title, 2) <= 0) ok = 0;
                }
                if (ok) {
                    RECT rc;
                    if (!GetWindowRect(h, &rc)) {
                        ok = 0;
                    } else if (rc.right - rc.left < 8 || rc.bottom - rc.top < 8) {
                        ok = 0;
                    } else if (pt.x >= rc.left && pt.x < rc.right && pt.y >= rc.top && pt.y < rc.bottom) {
                        return h;
                    }
                }
            }
        }
        h = next;
    }
    return NULL;
}

static void ct_pick_update(POINT screen_pt) {
    HWND target = ct_pick_target_at(screen_pt, g_pick.overlay);
    if (target == g_pick.target) return;
    g_pick.target = target;
    g_pick.has_target = target != NULL;
    if (target) {
        GetWindowRect(target, &g_pick.target_rect);
        GetWindowTextW(target, g_pick.target_title, CT_TITLE_CHARS);
        g_pick.target_title[CT_TITLE_CHARS - 1] = L'\0';
    } else {
        g_pick.target_title[0] = L'\0';
    }
    if (g_pick.visual) InvalidateRect(g_pick.visual, NULL, FALSE);
}

static void ct_pick_finish(HWND catcher, int result) {
    g_pick.result = result;
    KillTimer(catcher, 1);
    if (g_pick.visual) {
        DestroyWindow(g_pick.visual);
        g_pick.visual = NULL;
    }
    if (g_pick.dimmer) {
        DestroyWindow(g_pick.dimmer);
        g_pick.dimmer = NULL;
    }
    DestroyWindow(catcher);
}

static void ct_pick_paint(HDC dc) {
    RECT full = { 0, 0, g_pick.vw, g_pick.vh };
    FillRect(dc, &full, g_pick.key_brush);
    if (g_pick.has_target) {
        RECT r;
        r.left = g_pick.target_rect.left - g_pick.vx - 3;
        r.top = g_pick.target_rect.top - g_pick.vy - 3;
        r.right = g_pick.target_rect.right - g_pick.vx + 3;
        r.bottom = g_pick.target_rect.bottom - g_pick.vy + 3;
        const int bw = 4;
        RECT top = { r.left, r.top, r.right, r.top + bw };
        RECT bottom = { r.left, r.bottom - bw, r.right, r.bottom };
        RECT left = { r.left, r.top, r.left + bw, r.bottom };
        RECT right = { r.right - bw, r.top, r.right, r.bottom };
        FillRect(dc, &top, g_pick.border_brush);
        FillRect(dc, &bottom, g_pick.border_brush);
        FillRect(dc, &left, g_pick.border_brush);
        FillRect(dc, &right, g_pick.border_brush);
    }
    int panel_w = 760;
    if (panel_w > g_pick.vw - 32) panel_w = g_pick.vw - 32;
    if (panel_w < 240) panel_w = 240;
    const int panel_h = 90;
    int px = (g_pick.vw - panel_w) / 2;
    if (px < 16) px = 16;
    const int py = 32;
    RECT panel = { px, py, px + panel_w, py + panel_h };
    FillRect(dc, &panel, g_pick.panel_brush);
    RECT bar = { px, py, px + 6, py + panel_h };
    FillRect(dc, &bar, g_pick.border_brush);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(243, 246, 251));
    SelectObject(dc, g_pick.font_big);
    RECT t1 = { px + 22, py + 10, px + panel_w - 16, py + 42 };
    DrawTextW(dc, L"点击鼠标左键选择目标窗口，右键或 Esc 取消", -1, &t1,
              DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SetTextColor(dc, RGB(148, 163, 184));
    SelectObject(dc, g_pick.font_small);
    wchar_t line2[CT_TITLE_CHARS + 32];
    if (g_pick.has_target) {
        swprintf(line2, CT_TITLE_CHARS + 32, L"目标：%ls", g_pick.target_title);
    } else {
        swprintf(line2, CT_TITLE_CHARS + 32, L"将鼠标移到任意可见窗口上");
    }
    RECT t2 = { px + 22, py + 48, px + panel_w - 16, py + 80 };
    DrawTextW(dc, line2, -1, &t2, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
}

static LRESULT CALLBACK ct_picker_visual_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            ct_pick_paint(dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK ct_picker_dimmer_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK ct_picker_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_TIMER: {
            if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
                ct_pick_finish(hwnd, 2);
                return 0;
            }
            POINT sp;
            if (GetCursorPos(&sp)) ct_pick_update(sp);
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT sp = { (short)LOWORD(lp), (short)HIWORD(lp) };
            ClientToScreen(hwnd, &sp);
            ct_pick_update(sp);
            return 0;
        }
        case WM_LBUTTONUP: {
            POINT sp = { (short)LOWORD(lp), (short)HIWORD(lp) };
            ClientToScreen(hwnd, &sp);
            HWND target = ct_pick_target_at(sp, hwnd);
            if (target) {
                DWORD pid = 0;
                GetWindowThreadProcessId(target, &pid);
                if (pid != 0 && pid != GetCurrentProcessId()) {
                    g_pick.picked_pid = pid;
                    GetWindowTextW(target, g_pick.picked_title, CT_TITLE_CHARS);
                    g_pick.picked_title[CT_TITLE_CHARS - 1] = L'\0';
                    ct_pick_finish(hwnd, 1);
                }
            }
            return 0;
        }
        case WM_RBUTTONUP:
            ct_pick_finish(hwnd, 2);
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) ct_pick_finish(hwnd, 2);
            return 0;
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(NULL, IDC_CROSS));
            return TRUE;
        case WM_DESTROY:
            if (g_pick.loop_started) PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void ct_pick_hide_own(CtPicker *p) {
    p->hidden_count = 0;
    HWND h = GetTopWindow(NULL);
    while (h && p->hidden_count < CT_PICK_MAX_HIDDEN) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId() && IsWindowVisible(h)) {
            p->hidden[p->hidden_count++] = h;
        }
        h = GetWindow(h, GW_HWNDNEXT);
    }
    for (int i = 0; i < p->hidden_count; i++) {
        ShowWindow(p->hidden[i], SW_HIDE);
    }
}

static void ct_pick_restore_own(CtPicker *p) {
    for (int i = 0; i < p->hidden_count; i++) {
        ShowWindow(p->hidden[i], SW_SHOW);
    }
    if (p->hidden_count > 0) {
        SetForegroundWindow(p->hidden[0]);
    }
}

static void ct_pick_cleanup_resources(void) {
    if (g_pick.font_big) { DeleteObject(g_pick.font_big); g_pick.font_big = NULL; }
    if (g_pick.font_small) { DeleteObject(g_pick.font_small); g_pick.font_small = NULL; }
    if (g_pick.key_brush) { DeleteObject(g_pick.key_brush); g_pick.key_brush = NULL; }
    if (g_pick.border_brush) { DeleteObject(g_pick.border_brush); g_pick.border_brush = NULL; }
    if (g_pick.panel_brush) { DeleteObject(g_pick.panel_brush); g_pick.panel_brush = NULL; }
}

int ct_pick_window(char *buf, size_t cap) {
    if (!buf || cap == 0) return -(int)ERROR_INVALID_PARAMETER;
    buf[0] = '\0';
    memset(&g_pick, 0, sizeof(g_pick));
    g_pick.vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    g_pick.vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    g_pick.vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    g_pick.vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (g_pick.vw <= 0 || g_pick.vh <= 0) return -(int)ERROR_INVALID_DATA;

    ct_pick_hide_own(&g_pick);

    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSW wc;

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = ct_picker_proc;
    wc.hInstance = inst;
    wc.lpszClassName = CT_PICK_CLASS;
    wc.hCursor = LoadCursorW(NULL, IDC_CROSS);
    RegisterClassW(&wc);

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = ct_picker_dimmer_proc;
    wc.hInstance = inst;
    wc.lpszClassName = CT_PICK_DIM_CLASS;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassW(&wc);

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = ct_picker_visual_proc;
    wc.hInstance = inst;
    wc.lpszClassName = CT_PICK_VISUAL_CLASS;
    RegisterClassW(&wc);

    g_pick.key_brush = CreateSolidBrush(CT_PICK_KEY);
    g_pick.border_brush = CreateSolidBrush(RGB(76, 141, 255));
    g_pick.panel_brush = CreateSolidBrush(RGB(13, 18, 28));
    g_pick.font_big = CreateFontW(-24, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    g_pick.font_small = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");

    HWND catcher = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CT_PICK_CLASS, L"",
                                   WS_POPUP, g_pick.vx, g_pick.vy, g_pick.vw, g_pick.vh, NULL, NULL, inst, NULL);
    HWND dimmer = NULL;
    HWND visual = NULL;
    if (catcher) {
        SetLayeredWindowAttributes(catcher, 0, 1, LWA_ALPHA);
        dimmer = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                                 CT_PICK_DIM_CLASS, L"", WS_POPUP, g_pick.vx, g_pick.vy, g_pick.vw, g_pick.vh,
                                 NULL, NULL, inst, NULL);
        if (dimmer) SetLayeredWindowAttributes(dimmer, 0, 72, LWA_ALPHA);
        visual = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                                 CT_PICK_VISUAL_CLASS, L"", WS_POPUP, g_pick.vx, g_pick.vy, g_pick.vw, g_pick.vh,
                                 NULL, NULL, inst, NULL);
        if (visual) SetLayeredWindowAttributes(visual, CT_PICK_KEY, 255, LWA_COLORKEY);
    }
    if (!catcher || !dimmer || !visual) {
        int err = (int)GetLastError();
        if (visual) DestroyWindow(visual);
        if (dimmer) DestroyWindow(dimmer);
        if (catcher) DestroyWindow(catcher);
        ct_pick_cleanup_resources();
        ct_pick_restore_own(&g_pick);
        return -(err != 0 ? err : 1);
    }

    g_pick.overlay = catcher;
    g_pick.dimmer = dimmer;
    g_pick.visual = visual;
    ShowWindow(catcher, SW_SHOW);
    ShowWindow(dimmer, SW_SHOWNOACTIVATE);
    ShowWindow(visual, SW_SHOWNOACTIVATE);
    UpdateWindow(visual);
    SetForegroundWindow(catcher);
    SetFocus(catcher);
    SetTimer(catcher, 1, 30, NULL);

    g_pick.loop_started = 1;
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    ct_pick_cleanup_resources();
    g_pick.overlay = NULL;
    g_pick.dimmer = NULL;
    g_pick.visual = NULL;
    ct_pick_restore_own(&g_pick);

    if (g_pick.result != 1) return 0;

    char name[CT_NAME_CHARS * 4];
    char title[CT_TITLE_CHARS * 4];
    ct_process_name(g_pick.picked_pid, name, (int)sizeof(name));
    ct_utf8(g_pick.picked_title, CT_TITLE_CHARS - 1, title, (int)sizeof(title));
    ct_sanitize(name);
    ct_sanitize(title);
    ct_trim(name);
    ct_trim(title);
    if (name[0] == '\0') snprintf(name, sizeof(name), "未知进程");
    if (title[0] == '\0') snprintf(title, sizeof(title), "(无标题窗口)");
    int n = snprintf(buf, cap, "%lu\t%s\t%s\n", (unsigned long)g_pick.picked_pid, name, title);
    if (n <= 0 || (size_t)n >= cap) return -(int)ERROR_INSUFFICIENT_BUFFER;
    return n;
}

// Applies the embedded application icon (resource group #1) to this process's
// visible top-level windows once the UI window has been created.
static int ct_apply_icon_now(void) {
    HINSTANCE inst = GetModuleHandleW(NULL);
    HICON icon_big = (HICON)LoadImageW(inst, (LPCWSTR)MAKEINTRESOURCEW(1), IMAGE_ICON,
                                       GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
                                       LR_DEFAULTCOLOR | LR_SHARED);
    HICON icon_small = (HICON)LoadImageW(inst, (LPCWSTR)MAKEINTRESOURCEW(1), IMAGE_ICON,
                                         GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                         LR_DEFAULTCOLOR | LR_SHARED);
    if (!icon_big && !icon_small) return 0;
    int applied = 0;
    HWND h = GetTopWindow(NULL);
    while (h) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId() && IsWindowVisible(h)) {
            wchar_t cls[128];
            cls[0] = L'\0';
            GetClassNameW(h, cls, 128);
            if (wcsncmp(cls, L"CountdownTimerWindowPicker", 26) != 0) {
                if (icon_big) SendMessageW(h, WM_SETICON, ICON_BIG, (LPARAM)icon_big);
                if (icon_small) SendMessageW(h, WM_SETICON, ICON_SMALL, (LPARAM)icon_small);
                applied++;
            }
        }
        h = GetWindow(h, GW_HWNDNEXT);
    }
    return applied;
}

static DWORD WINAPI ct_icon_thread(LPVOID param) {
    (void)param;
    for (int i = 0; i < 120; i++) {
        if (ct_apply_icon_now() > 0) break;
        Sleep(50);
    }
    return 0;
}

void ct_apply_icon_async(void) {
    HANDLE t = CreateThread(NULL, 0, ct_icon_thread, NULL, 0, NULL);
    if (t) CloseHandle(t);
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
