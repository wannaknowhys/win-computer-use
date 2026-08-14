#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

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

static BOOL CALLBACK list_proc(HWND hwnd, LPARAM lparam) {
    ListCtx *ctx = (ListCtx *)lparam;
    if (!IsWindowVisible(hwnd) || GetWindowTextLengthW(hwnd) <= 0) return TRUE;
    if (!ctx->first) jsb_char(ctx->sb, ',');
    ctx->first = 0;
    jsb_obj_open(ctx->sb);
    jsb_kv_start(ctx->sb, "hwnd");
    jsb_int(ctx->sb, (long long)(intptr_t)hwnd);
    jsb_char(ctx->sb, ',');
    jsb_kv_start(ctx->sb, "title");
    emit_title(ctx->sb, hwnd);
    jsb_obj_close(ctx->sb);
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
    HWND h = GetForegroundWindow();
    jsb_obj_open(out);
    jsb_kv_start(out, "hwnd");
    jsb_int(out, (long long)(intptr_t)h);
    jsb_char(out, ',');
    jsb_kv_start(out, "title");
    emit_title(out, h);
    jsb_obj_close(out);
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

    if (IsIconic(cx.best)) ShowWindow(cx.best, SW_RESTORE);
    if (GetForegroundWindow() != cx.best) {
        DWORD fg = GetWindowThreadProcessId(GetForegroundWindow(), NULL);
        DWORD me = GetCurrentThreadId();
        int attached = fg && fg != me ? AttachThreadInput(fg, me, TRUE) : 0;
        BringWindowToTop(cx.best);
        SetForegroundWindow(cx.best);
        if (attached) AttachThreadInput(fg, me, FALSE);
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