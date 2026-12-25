#include "cu.h"

#include <windows.h>
#include <stdlib.h>
#include <string.h>

#include "ops.h"
#include "capture.h"
#include "input.h"
#include "win.h"
#include "rpc.h"

/* result helpers: write a full JSON value for "result" */

static void result_ok(Jsb *out) {
    jsb_obj_open(out);
    jsb_kv_start(out, "ok");
    jsb_puts(out, "true");
    jsb_obj_close(out);
}

static void result_fail(Jsb *out) {
    jsb_obj_open(out);
    jsb_kv_start(out, "ok");
    jsb_puts(out, "false");
    jsb_obj_close(out);
}

static void result_fail_msg(Jsb *out, const char *msg) {
    jsb_obj_open(out);
    jsb_kv_start(out, "ok");
    jsb_puts(out, "false");
    jsb_char(out, ',');
    jsb_kv_start(out, "error");
    jsb_str(out, msg);
    jsb_obj_close(out);
}

static int param_intd(const JsonValue *p, const char *key, int def) {
    double d;
    if (json_as_num(json_get(p, key), &d) == 0) return (int)d;
    return def;
}

static int button_str(const char *name) {
    if (!name) return 0;
    if (strcmp(name, "left") == 0 || strcmp(name, "0") == 0) return 0;
    if (strcmp(name, "right") == 0 || strcmp(name, "1") == 0) return 1;
    if (strcmp(name, "middle") == 0 || strcmp(name, "2") == 0) return 2;
    return -1;
}

static int have_xy(const JsonValue *p, int *x, int *y) {
    double xd, yd;
    if (json_as_num(json_get(p, "x"), &xd) != 0 ||
        json_as_num(json_get(p, "y"), &yd) != 0)
        return 0;
    *x = (int)xd;
    *y = (int)yd;
    return 1;
}

/* Parse params.hwnd as a JSON number or a numeric string (decimal or 0x
   hex, as the shell/CLI usually passes it). Returns 0 when absent or
   unparsable. */
static int param_hwnd(const JsonValue *p, HWND *out) {
    double d;
    if (json_as_num(json_get(p, "hwnd"), &d) == 0) {
        *out = (HWND)(intptr_t)(long long)d;
        return 1;
    }
    const char *s = json_as_str(json_get(p, "hwnd"));
    if (s && *s) {
        char *end = NULL;
        long long v = strtoll(s, &end, 0);
        if (end != s && *end == 0) {
            *out = (HWND)(intptr_t)v;
            return 1;
        }
    }
    return 0;
}

/* Emit {"ok":true, "rect":{x,y,w,h}} from a RECT. */
static void result_rect(Jsb *out, const RECT *r) {
    jsb_obj_open(out);
    jsb_kv_start(out, "ok");
    jsb_puts(out, "true");
    jsb_char(out, ',');
    jsb_kv_start(out, "rect");
    jsb_obj_open(out);
    jsb_kv_start(out, "x");
    jsb_int(out, r->left);
    jsb_char(out, ',');
    jsb_kv_start(out, "y");
    jsb_int(out, r->top);
    jsb_char(out, ',');
    jsb_kv_start(out, "w");
    jsb_int(out, r->right - r->left);
    jsb_char(out, ',');
    jsb_kv_start(out, "h");
    jsb_int(out, r->bottom - r->top);
    jsb_obj_close(out);
    jsb_obj_close(out);
}

/* Emit {"ok":true, "minimized":b, "maximized":b} for a window's state. */
static void result_show_state(Jsb *out, HWND h) {
    jsb_obj_open(out);
    jsb_kv_start(out, "ok");
    jsb_puts(out, "true");
    jsb_char(out, ',');
    jsb_kv_start(out, "minimized");
    jsb_puts(out, IsIconic(h) ? "true" : "false");
    jsb_char(out, ',');
    jsb_kv_start(out, "maximized");
    jsb_puts(out, IsZoomed(h) ? "true" : "false");
    jsb_obj_close(out);
}

static int op_ping(const JsonValue *p, Jsb *out) {
    (void)p;
    jsb_str(out, "pong");
    return 0;
}

static int op_screen_info(const JsonValue *p, Jsb *out) {
    (void)p;
    HDC hdc = GetDC(NULL);
    int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(NULL, hdc);

    jsb_obj_open(out);
    jsb_kv_start(out, "width");
    jsb_int(out, GetSystemMetrics(SM_CXSCREEN));
    jsb_char(out, ',');
    jsb_kv_start(out, "height");
    jsb_int(out, GetSystemMetrics(SM_CYSCREEN));
    jsb_char(out, ',');
    jsb_kv_start(out, "virtual_left");
    jsb_int(out, GetSystemMetrics(SM_XVIRTUALSCREEN));
    jsb_char(out, ',');
    jsb_kv_start(out, "virtual_top");
    jsb_int(out, GetSystemMetrics(SM_YVIRTUALSCREEN));
    jsb_char(out, ',');
    jsb_kv_start(out, "virtual_width");
    jsb_int(out, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    jsb_char(out, ',');
    jsb_kv_start(out, "virtual_height");
    jsb_int(out, GetSystemMetrics(SM_CYVIRTUALSCREEN));
    jsb_char(out, ',');
    jsb_kv_start(out, "dpi");
    jsb_int(out, dpi);
    jsb_char(out, ',');
    jsb_kv_start(out, "monitors");
    jsb_int(out, GetSystemMetrics(SM_CMONITORS));
    jsb_obj_close(out);
    return 0;
}

static int op_mouse_pos(const JsonValue *p, Jsb *out) {
    (void)p;
    POINT pt;
    GetCursorPos(&pt);
    jsb_obj_open(out);
    jsb_kv_start(out, "x");
    jsb_int(out, pt.x);
    jsb_char(out, ',');
    jsb_kv_start(out, "y");
    jsb_int(out, pt.y);
    jsb_obj_close(out);
    return 0;
}

static int op_capture(const JsonValue *p, Jsb *out) {
    const char *req_fmt = json_as_str(json_get(p, "format"));
    const char *out_fmt = (req_fmt && *req_fmt) ? req_fmt : "png";
    int want_png = (strcmp(out_fmt, "png") == 0);
    int want_bgra = (strcmp(out_fmt, "bgra") == 0);
    if (!want_png && !want_bgra) {
        result_fail_msg(out, "format must be 'png' or 'bgra'");
        return 0;
    }

    char err[256];
    Shot s;
    if (shot_take(p, &s, err, sizeof(err)) != 0) {
        result_fail_msg(out, err);
        return 0;
    }

    unsigned char *png = NULL;
    const unsigned char *payload = s.bgra;
    size_t payload_len = s.size;
    if (want_png) {
        if (shot_encode_png(&s, &png, &payload_len, err, sizeof(err)) != 0) {
            shot_free(&s);
            result_fail_msg(out, err);
            return 0;
        }
        payload = png;
    }

    size_t b64len = ((payload_len + 2) / 3) * 4;
    char *buf = (char *)malloc(b64len + 1);
    if (!buf) {
        if (png) free(png);
        shot_free(&s);
        return -1;
    }
    b64_encode(payload, payload_len, buf);
    buf[b64len] = 0;

    jsb_obj_open(out);
    jsb_kv_start(out, "ok");
    jsb_puts(out, "true");
    jsb_char(out, ',');
    jsb_kv_start(out, "x");
    jsb_int(out, s.x);
    jsb_char(out, ',');
    jsb_kv_start(out, "y");
    jsb_int(out, s.y);
    jsb_char(out, ',');
    jsb_kv_start(out, "width");
    jsb_int(out, s.w);
    jsb_char(out, ',');
    jsb_kv_start(out, "height");
    jsb_int(out, s.h);
    jsb_char(out, ',');
    jsb_kv_start(out, "format");
    jsb_str(out, out_fmt);
    jsb_char(out, ',');
    jsb_kv_start(out, "data");
    jsb_str(out, buf);
    jsb_obj_close(out);

    free(buf);
    if (png) free(png);
    shot_free(&s);
    return 0;
}

static int op_mode_set(const JsonValue *p, Jsb *out) {
    if (input_mode_set(json_as_str(json_get(p, "mode"))) != 0) {
        result_fail(out);
        return 0;
    }
    result_ok(out);
    return 0;
}

static int op_mouse_move(const JsonValue *p, Jsb *out) {
    int x, y;
    if (!have_xy(p, &x, &y)) {
        result_fail(out);
        return 0;
    }
    input_move_absolute(x, y);
    result_ok(out);
    return 0;
}

static int op_mouse_move_delta(const JsonValue *p, Jsb *out) {
    double dx, dy;
    if (json_as_num(json_get(p, "dx"), &dx) != 0 ||
        json_as_num(json_get(p, "dy"), &dy) != 0) {
        result_fail(out);
        return 0;
    }
    input_move_relative((int)dx, (int)dy);
    result_ok(out);
    return 0;
}

static int op_mouse_click(const JsonValue *p, Jsb *out) {
    int b = button_str(json_as_str(json_get(p, "button")));
    if (b < 0) {
        result_fail(out);
        return 0;
    }
    int x, y;
    if (have_xy(p, &x, &y)) input_move_absolute(x, y);
    int count = param_intd(p, "count", 1);
    for (int i = 0; i < count; i++) {
        input_button(b, 1);
        input_button(b, 0);
    }
    result_ok(out);
    return 0;
}

static int op_mouse_down(const JsonValue *p, Jsb *out) {
    int b = button_str(json_as_str(json_get(p, "button")));
    if (b < 0) {
        result_fail(out);
        return 0;
    }
    input_button(b, 1);
    result_ok(out);
    return 0;
}

static int op_mouse_up(const JsonValue *p, Jsb *out) {
    int b = button_str(json_as_str(json_get(p, "button")));
    if (b < 0) {
        result_fail(out);
        return 0;
    }
    input_button(b, 0);
    result_ok(out);
    return 0;
}

static int op_mouse_drag(const JsonValue *p, Jsb *out) {
    double x1, y1, x2, y2;
    if (json_as_num(json_get(p, "x1"), &x1) != 0 ||
        json_as_num(json_get(p, "y1"), &y1) != 0 ||
        json_as_num(json_get(p, "x2"), &x2) != 0 ||
        json_as_num(json_get(p, "y2"), &y2) != 0) {
        result_fail(out);
        return 0;
    }
    int b = button_str(json_as_str(json_get(p, "button")));
    if (b < 0) b = 0;
    int steps = param_intd(p, "steps", 20);
    if (steps < 2) steps = 2;

    input_move_absolute((int)x1, (int)y1);
    input_button(b, 1);
    for (int i = 1; i <= steps; i++) {
        input_move_absolute((int)(x1 + (x2 - x1) * i / steps),
                            (int)(y1 + (y2 - y1) * i / steps));
        Sleep(2);
    }
    input_button(b, 0);
    result_ok(out);
    return 0;
}

static int op_mouse_wheel(const JsonValue *p, Jsb *out) {
    int x, y;
    if (have_xy(p, &x, &y)) input_move_absolute(x, y);
    input_wheel(param_intd(p, "delta", 0));
    result_ok(out);
    return 0;
}

static int op_mouse_recenter(const JsonValue *p, Jsb *out) {
    int x, y;
    if (!have_xy(p, &x, &y)) {
        result_fail(out);
        return 0;
    }
    input_recenter(x, y);
    result_ok(out);
    return 0;
}

static int op_key_event(const JsonValue *p, Jsb *out, int down) {
    const char *k = json_as_str(json_get(p, "key"));
    if (!k || input_key2(k, down) != 0) {
        result_fail(out);
        return 0;
    }
    result_ok(out);
    return 0;
}

static int op_key_press(const JsonValue *p, Jsb *out) {
    const char *k = json_as_str(json_get(p, "key"));
    if (!k || input_press(k) != 0) {
        result_fail(out);
        return 0;
    }
    result_ok(out);
    return 0;
}

static int op_key_down(const JsonValue *p, Jsb *out) { return op_key_event(p, out, 1); }
static int op_key_up(const JsonValue *p, Jsb *out) { return op_key_event(p, out, 0); }

static int op_key_combo(const JsonValue *p, Jsb *out) {
    const JsonValue *keys = json_get(p, "keys");
    if (!json_is_arr(keys)) {
        result_fail(out);
        return 0;
    }
    const char *names[16];
    int n = 0;
    for (size_t i = 0; i < keys->na && n < 16; i++) {
        const char *s = json_as_str(keys->a[i]);
        if (!s) {
            result_fail(out);
            return 0;
        }
        names[n++] = s;
    }
    if (input_combo(names, n) != 0) {
        result_fail(out);
        return 0;
    }
    result_ok(out);
    return 0;
}

static int op_key_type(const JsonValue *p, Jsb *out) {
    const char *text = json_as_str(json_get(p, "text"));
    if (!text || input_type(text) != 0) {
        result_fail(out);
        return 0;
    }
    result_ok(out);
    return 0;
}

static int op_clipboard_get(const JsonValue *p, Jsb *out) {
    (void)p;
    char *text = NULL;
    if (clip_get_text(&text) != 0 || !text) {
        result_fail(out);
        return 0;
    }
    jsb_obj_open(out);
    jsb_kv_start(out, "ok");
    jsb_puts(out, "true");
    jsb_char(out, ',');
    jsb_kv_start(out, "text");
    jsb_str(out, text);
    jsb_obj_close(out);
    free(text);
    return 0;
}

static int op_clipboard_set(const JsonValue *p, Jsb *out) {
    const char *text = json_as_str(json_get(p, "text"));
    if (!text || clip_set_text(text) != 0) {
        result_fail(out);
        return 0;
    }
    result_ok(out);
    return 0;
}

static int op_window_list(const JsonValue *p, Jsb *out) {
    (void)p;
    return wnd_list_build(out);
}

static int op_foreground(const JsonValue *p, Jsb *out) {
    (void)p;
    return wnd_foreground_build(out);
}

static int op_window_focus(const JsonValue *p, Jsb *out) {
    char err[256];
    HWND h;
    if (param_hwnd(p, &h)) {
        /* hwnd wins when both are given: exact addressing, no ambiguity. */
        if (wnd_focus_hwnd(h, err, sizeof(err)) != 0) {
            result_fail_msg(out, err);
            return 0;
        }
        result_ok(out);
        return 0;
    }
    const char *title = json_as_str(json_get(p, "title"));
    if (!title) {
        result_fail(out);
        return 0;
    }
    if (wnd_focus_title(title, err, sizeof(err)) != 0) {
        result_fail_msg(out, err);
        return 0;
    }
    result_ok(out);
    return 0;
}

static int op_window_info(const JsonValue *p, Jsb *out) {
    HWND h;
    if (!param_hwnd(p, &h)) {
        result_fail(out);
        return 0;
    }
    char err[256];
    if (wnd_info(h, out, err, sizeof(err)) != 0) {
        rpc_set_last_error(err);
        return -1;
    }
    return 0;
}

static int op_window_find(const JsonValue *p, Jsb *out) {
    WndFindFilter f;
    memset(&f, 0, sizeof(f));
    f.title = json_as_str(json_get(p, "title"));
    f.cls = json_as_str(json_get(p, "class"));
    double d;
    if (json_as_num(json_get(p, "pid"), &d) == 0) {
        f.has_pid = 1;
        f.pid = (unsigned long)d;
    }
    int b;
    if (json_as_bool(json_get(p, "visible"), &b) == 0) {
        f.has_visible = 1;
        f.visible = b;
    }
    if (wnd_find_build(out, &f) != 0) {
        rpc_set_last_error("bad find filter (empty title or class)");
        return -1;
    }
    return 0;
}

static int op_window_move(const JsonValue *p, Jsb *out) {
    HWND h;
    if (!param_hwnd(p, &h)) {
        result_fail(out);
        return 0;
    }
    int x, y;
    if (!have_xy(p, &x, &y)) {
        result_fail(out);
        return 0;
    }
    /* w/h absent (or <= 0) keep the current size. */
    int w = param_intd(p, "w", -1);
    int hh = param_intd(p, "h", -1);
    char err[256];
    RECT r;
    if (wnd_move(h, x, y, w, hh, err, sizeof(err), &r) != 0) {
        rpc_set_last_error(err);
        return -1;
    }
    result_rect(out, &r);
    return 0;
}

static int op_window_show(const JsonValue *p, Jsb *out, int cmd) {
    HWND h;
    if (!param_hwnd(p, &h)) {
        result_fail(out);
        return 0;
    }
    char err[256];
    if (wnd_show_state(h, cmd, err, sizeof(err)) != 0) {
        rpc_set_last_error(err);
        return -1;
    }
    result_show_state(out, h);
    return 0;
}

static int op_window_minimize(const JsonValue *p, Jsb *out) {
    return op_window_show(p, out, SW_MINIMIZE);
}

static int op_window_maximize(const JsonValue *p, Jsb *out) {
    return op_window_show(p, out, SW_MAXIMIZE);
}

static int op_window_restore(const JsonValue *p, Jsb *out) {
    return op_window_show(p, out, SW_RESTORE);
}

static int op_window_close(const JsonValue *p, Jsb *out) {
    HWND h;
    if (!param_hwnd(p, &h)) {
        result_fail(out);
        return 0;
    }
    char err[256];
    if (wnd_close(h, err, sizeof(err)) != 0) {
        rpc_set_last_error(err);
        return -1;
    }
    result_ok(out);
    return 0;
}

static int op_health(const JsonValue *p, Jsb *out) {
    (void)p;
    return session_self(out);
}

static int g_restart_requested = 0;

int controller_restart(void) {
    g_restart_requested = 1;
    return 0;
}

int controller_is_restarting(void) {
    return g_restart_requested;
}

static int op_restart(const JsonValue *p, Jsb *out) {
    (void)p;
    result_ok(out);
    controller_restart();
    return 0;
}

static const OpEntry g_ops[] = {
    {"ping", op_ping},
    {"screen_info", op_screen_info},
    {"mouse_pos", op_mouse_pos},
    {"capture", op_capture},
    {"mode_set", op_mode_set},
    {"mouse_move", op_mouse_move},
    {"mouse_move_delta", op_mouse_move_delta},
    {"mouse_click", op_mouse_click},
    {"mouse_down", op_mouse_down},
    {"mouse_up", op_mouse_up},
    {"mouse_drag", op_mouse_drag},
    {"mouse_wheel", op_mouse_wheel},
    {"mouse_recenter", op_mouse_recenter},
    {"key_press", op_key_press},
    {"key_down", op_key_down},
    {"key_up", op_key_up},
    {"key_combo", op_key_combo},
    {"key_type", op_key_type},
    {"clipboard_get", op_clipboard_get},
    {"clipboard_set", op_clipboard_set},
    {"window_list", op_window_list},
    {"window_focus", op_window_focus},
    {"window_info", op_window_info},
    {"window_find", op_window_find},
    {"window_move", op_window_move},
    {"window_minimize", op_window_minimize},
    {"window_maximize", op_window_maximize},
    {"window_restore", op_window_restore},
    {"window_close", op_window_close},
    {"foreground", op_foreground},
    {"health", op_health},
    {"restart", op_restart},
    {NULL, NULL},
};

const OpEntry *op_find(const char *name) {
    for (const OpEntry *e = g_ops; e->name; e++) {
        if (strcmp(e->name, name) == 0) return e;
    }
    return NULL;
}