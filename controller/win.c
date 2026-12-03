#include "cu.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"
#include "win.h"

/* ---- utf8 helpers ---- */

static char *wide_to_utf8(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *s = (char *)malloc((size_t)n);
    if (!s) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}

static wchar_t *utf8_to_wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

/* ---- window list ---- */

typedef struct {
    Jsb *sb;
    int first;
} ListCtx;

static void emit_title(Jsb *out, HWND h) {
    int len = GetWindowTextLengthW(h);
    if (len <= 0) {
        jsb_str(out, "");
        return;
    }
    wchar_t *buf = (wchar_t *)malloc(((size_t)len + 1) * sizeof(wchar_t));
    if (!buf) {
        jsb_str(out, "");
        return;
    }
    GetWindowTextW(h, buf, len + 1);
    char *t = wide_to_utf8(buf);
    free(buf);
    if (t) {
        jsb_str(out, t);
        free(t);
    } else {
        jsb_str(out, "");
    }
}

/* Full window record: { hwnd, title, class, pid, rect: {x,y,w,h},
   visible, minimized, maximized }. Rect is the outer (window) rect in
   virtual-desktop pixels. */
static void emit_window_record(Jsb *out, HWND h) {
    RECT r = { 0, 0, 0, 0 };
    GetWindowRect(h, &r);
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    wchar_t cls[256];
    int clen = GetClassNameW(h, cls, 256);
    char *cls_u8 = clen > 0 ? wide_to_utf8(cls) : NULL;

    jsb_obj_open(out);
    jsb_kv_start(out, "hwnd");
    jsb_int(out, (long long)(intptr_t)h);
    jsb_char(out, ',');
    jsb_kv_start(out, "title");
    emit_title(out, h);
    jsb_char(out, ',');
    jsb_kv_start(out, "class");
    jsb_str(out, cls_u8 ? cls_u8 : "");
    jsb_char(out, ',');
    jsb_kv_start(out, "pid");
    jsb_int(out, (long long)pid);
    jsb_char(out, ',');
    jsb_kv_start(out, "rect");
    jsb_obj_open(out);
    jsb_kv_start(out, "x");
    jsb_int(out, r.left);
    jsb_char(out, ',');
    jsb_kv_start(out, "y");
    jsb_int(out, r.top);
    jsb_char(out, ',');
    jsb_kv_start(out, "w");
    jsb_int(out, r.right - r.left);
    jsb_char(out, ',');
    jsb_kv_start(out, "h");
    jsb_int(out, r.bottom - r.top);
    jsb_obj_close(out);
    jsb_char(out, ',');
    jsb_kv_start(out, "visible");
    jsb_puts(out, IsWindowVisible(h) ? "true" : "false");
    jsb_char(out, ',');
    jsb_kv_start(out, "minimized");
    jsb_puts(out, IsIconic(h) ? "true" : "false");
    jsb_char(out, ',');
    jsb_kv_start(out, "maximized");
    jsb_puts(out, IsZoomed(h) ? "true" : "false");
    jsb_obj_close(out);
    if (cls_u8) free(cls_u8);
}

static BOOL CALLBACK list_proc(HWND hwnd, LPARAM lparam) {
    ListCtx *ctx = (ListCtx *)lparam;
    if (!IsWindowVisible(hwnd) || GetWindowTextLengthW(hwnd) <= 0) return TRUE;
    if (!ctx->first) jsb_char(ctx->sb, ',');
    ctx->first = 0;
    emit_window_record(ctx->sb, hwnd);
    return TRUE;
}

int wnd_list_build(Jsb *out) {
    jsb_arr_open(out);
    ListCtx ctx = { out, 1 };
    EnumWindows(list_proc, (LPARAM)&ctx);
    jsb_arr_close(out);
    return 0;
}

int wnd_foreground_build(Jsb *out) {
    emit_window_record(out, GetForegroundWindow());
    return 0;
}

/* Full record for one window; -1 + err when the hwnd is not a window. */
int wnd_info(HWND h, Jsb *out, char *err, size_t errsz) {
    if (!IsWindow(h)) {
        snprintf(err, errsz, "unknown hwnd %lld", (long long)(intptr_t)h);
        return -1;
    }
    emit_window_record(out, h);
    return 0;
}

/* ---- window focus by title substring ---- */

typedef struct {
    wchar_t *needle;
    size_t nlen;
    HWND best;
} FindCtx;

static int title_contains(HWND hwnd, const FindCtx *cx) {
    int len = GetWindowTextLengthW(hwnd);
    if (len <= 0 || (size_t)len < cx->nlen) return 0;
    wchar_t *buf = (wchar_t *)malloc(((size_t)len + 1) * sizeof(wchar_t));
    if (!buf) return 0;
    GetWindowTextW(hwnd, buf, len + 1);
    int hit = 0;
    for (int i = 0; i <= len - (int)cx->nlen; i++) {
        if (_wcsnicmp(buf + i, cx->needle, cx->nlen) == 0) {
            hit = 1;
            break;
        }
    }
    free(buf);
    return hit;
}

static BOOL CALLBACK find_proc(HWND hwnd, LPARAM lparam) {
    FindCtx *cx = (FindCtx *)lparam;
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (title_contains(hwnd, cx)) {
        cx->best = hwnd;
        return FALSE; /* first match is enough */
    }
    return TRUE;
}

/* Bring an exact hwnd to the foreground. Restores it first if minimized.
   Plain SetForegroundWindow fails under the foreground lock when called
   from a background process, so the calling thread is temporarily attached
   to the foreground thread's input queue. The switch is verified: a
   failure is reported, not silently swallowed. */
static int focus_hwnd(HWND h, char *err, size_t errsz) {
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    if (GetForegroundWindow() != h) {
        DWORD fg = GetWindowThreadProcessId(GetForegroundWindow(), NULL);
        DWORD me = GetCurrentThreadId();
        int attached = fg && fg != me ? AttachThreadInput(fg, me, TRUE) : 0;
        BringWindowToTop(h);
        SetForegroundWindow(h);
        if (attached) AttachThreadInput(fg, me, FALSE);
    }
    if (GetForegroundWindow() != h) {
        snprintf(err, errsz, "could not bring hwnd %lld to foreground",
                 (long long)(intptr_t)h);
        return -1;
    }
    return 0;
}

int wnd_focus_hwnd(HWND h, char *err, size_t errsz) {
    if (!IsWindow(h)) {
        snprintf(err, errsz, "unknown hwnd %lld", (long long)(intptr_t)h);
        return -1;
    }
    return focus_hwnd(h, err, errsz);
}

int wnd_focus_title(const char *needle, char *err, size_t errsz) {
    wchar_t *w = utf8_to_wide(needle);
    if (!w || w[0] == 0) {
        snprintf(err, errsz, "bad needle");
        return -1;
    }
    FindCtx cx = { w, wcslen(w), NULL };
    EnumWindows(find_proc, (LPARAM)&cx);
    size_t wlen = 0;
    (void)wlen;
    if (!cx.best) {
        free(w);
        snprintf(err, errsz, "no visible window title contains that text");
        return -1;
    }
    free(w);

    return focus_hwnd(cx.best, err, errsz);
}

/* ---- window find (by title substring / class / pid / visibility) ---- */

typedef struct {
    wchar_t *title;  /* substring, case-insensitive, or NULL */
    size_t tlen;
    wchar_t *cls;    /* exact class name, case-insensitive, or NULL */
    int has_pid;
    DWORD pid;
    int has_visible;
    int visible;
    Jsb *sb;
    int first;
} FindWinCtx;

static int win_matches(FindWinCtx *cx, HWND h) {
    if (cx->title) {
        int len = GetWindowTextLengthW(h);
        if (len <= 0 || (size_t)len < cx->tlen) return 0;
        wchar_t *buf = (wchar_t *)malloc(((size_t)len + 1) * sizeof(wchar_t));
        if (!buf) return 0;
        GetWindowTextW(h, buf, len + 1);
        int hit = 0;
        for (int i = 0; i <= len - (int)cx->tlen; i++) {
            if (_wcsnicmp(buf + i, cx->title, cx->tlen) == 0) { hit = 1; break; }
        }
        free(buf);
        if (!hit) return 0;
    }
    if (cx->cls) {
        wchar_t cbuf[256];
        if (GetClassNameW(h, cbuf, 256) == 0) return 0;
        if (_wcsicmp(cbuf, cx->cls) != 0) return 0;
    }
    if (cx->has_pid) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != cx->pid) return 0;
    }
    if (cx->has_visible && (IsWindowVisible(h) ? 1 : 0) != cx->visible) return 0;
    return 1;
}

static BOOL CALLBACK find_win_proc(HWND hwnd, LPARAM lparam) {
    FindWinCtx *cx = (FindWinCtx *)lparam;
    if (!win_matches(cx, hwnd)) return TRUE;
    if (!cx->first) jsb_char(cx->sb, ',');
    cx->first = 0;
    emit_window_record(cx->sb, hwnd);
    return TRUE;
}

int wnd_find_build(Jsb *out, const WndFindFilter *f) {
    wchar_t *title = NULL, *cls = NULL;
    if (f->title) {
        title = utf8_to_wide(f->title);
        if (!title || title[0] == 0) { free(title); return -1; }
    }
    if (f->cls) {
        cls = utf8_to_wide(f->cls);
        if (!cls || cls[0] == 0) { free(title); free(cls); return -1; }
    }
    FindWinCtx cx = { title, title ? wcslen(title) : 0, cls,
                      f->has_pid, f->pid, f->has_visible, f->visible, out, 1 };
    jsb_arr_open(out);
    EnumWindows(find_win_proc, (LPARAM)&cx);
    jsb_arr_close(out);
    free(title);
    free(cls);
    return 0;
}

/* ---- window move / show-state / close (hwnd-addressed) ---- */

int wnd_move(HWND h, int x, int y, int w, int hh, char *err, size_t errsz, RECT *out_rect) {
    if (!IsWindow(h)) {
        snprintf(err, errsz, "unknown hwnd %lld", (long long)(intptr_t)h);
        return -1;
    }
    RECT cur = { 0, 0, 0, 0 };
    if (!GetWindowRect(h, &cur)) {
        snprintf(err, errsz, "cannot read rect of hwnd %lld", (long long)(intptr_t)h);
        return -1;
    }
    if (w <= 0) w = cur.right - cur.left;
    if (hh <= 0) hh = cur.bottom - cur.top;
    /* A maximized window ignores MoveWindow visually; restore first. */
    if (IsIconic(h) || IsZoomed(h)) ShowWindow(h, SW_RESTORE);
    if (!MoveWindow(h, x, y, w, hh, TRUE)) {
        snprintf(err, errsz, "MoveWindow failed for hwnd %lld",
                 (long long)(intptr_t)h);
        return -1;
    }
    if (!GetWindowRect(h, out_rect)) {
        snprintf(err, errsz, "cannot read rect of hwnd %lld after move",
                 (long long)(intptr_t)h);
        return -1;
    }
    return 0;
}

int wnd_show_state(HWND h, int cmd, char *err, size_t errsz) {
    if (!IsWindow(h)) {
        snprintf(err, errsz, "unknown hwnd %lld", (long long)(intptr_t)h);
        return -1;
    }
    ShowWindow(h, cmd);
    /* Verify the state actually took: a hung or uncooperative window may
       ignore the request. */
    if (cmd == SW_MINIMIZE && !IsIconic(h)) {
        snprintf(err, errsz, "window %lld did not minimize", (long long)(intptr_t)h);
        return -1;
    }
    if (cmd == SW_MAXIMIZE && !IsZoomed(h)) {
        snprintf(err, errsz, "window %lld did not maximize", (long long)(intptr_t)h);
        return -1;
    }
    if (cmd == SW_RESTORE && (IsIconic(h) || IsZoomed(h))) {
        snprintf(err, errsz, "window %lld did not restore", (long long)(intptr_t)h);
        return -1;
    }
    return 0;
}

int wnd_close(HWND h, char *err, size_t errsz) {
    if (!IsWindow(h)) {
        snprintf(err, errsz, "unknown hwnd %lld", (long long)(intptr_t)h);
        return -1;
    }
    /* Polite close: the app may prompt to save. Nothing is forced. */
    if (!PostMessageW(h, WM_CLOSE, 0, 0)) {
        snprintf(err, errsz, "cannot post WM_CLOSE to hwnd %lld",
                 (long long)(intptr_t)h);
        return -1;
    }
    return 0;
}

/* ---- clipboard ---- */

int clip_get_text(char **text) {
    *text = NULL;
    if (!OpenClipboard(NULL)) return -1;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (!h) {
        CloseClipboard();
        return -1;
    }
    const wchar_t *w = (const wchar_t *)GlobalLock(h);
    if (!w) {
        CloseClipboard();
        return -1;
    }
    char *s = wide_to_utf8(w);
    GlobalUnlock(h);
    CloseClipboard();
    if (!s) return -1;
    *text = s;
    return 0;
}

int clip_set_text(const char *text) {
    wchar_t *w = utf8_to_wide(text);
    if (!w) return -1;
    size_t bytes = (wcslen(w) + 1) * sizeof(wchar_t);
    HANDLE h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!h) {
        free(w);
        return -1;
    }
    void *dst = GlobalLock(h);
    if (!dst) {
        GlobalFree(h);
        free(w);
        return -1;
    }
    memcpy(dst, w, bytes);
    GlobalUnlock(h);
    free(w);

    int r = -1;
    if (OpenClipboard(NULL)) {
        if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, h) != NULL) r = 0;
        CloseClipboard();
        if (r != 0) GlobalFree(h); /* SetClipboardData owns it on success */
    } else {
        GlobalFree(h);
    }
    return r;
}

/* ---- session diagnostics ---- */

int session_self(Jsb *out) {
    DWORD sid = 0;
    BOOL have = ProcessIdToSessionId(GetCurrentProcessId(), &sid);

    HDESK desk = GetThreadDesktop(GetCurrentThreadId());
    wchar_t name[256] = L"";
    if (desk) {
        DWORD need = 0;
        GetUserObjectInformationW(desk, UOI_NAME, name, sizeof(name), &need);
        if (need > sizeof(name)) name[0] = 0;
    }

    char *desk_u8 = name[0] ? wide_to_utf8(name) : NULL;
    BOOL interactive = have && sid != 0 && name[0] && _wcsicmp(name, L"Default") == 0;

    jsb_obj_open(out);
    jsb_kv_start(out, "session_id");
    jsb_int(out, have ? (long long)sid : -1);
    jsb_char(out, ',');
    jsb_kv_start(out, "desktop");
    jsb_str(out, desk_u8 ? desk_u8 : "");
    jsb_char(out, ',');
    jsb_kv_start(out, "interactive");
    jsb_puts(out, interactive ? "true" : "false");
    jsb_obj_close(out);

    if (desk_u8) free(desk_u8);
    return 0;
}