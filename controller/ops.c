#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <stdlib.h>
#include <string.h>

#include "ops.h"
#include "capture.h"
#include "input.h"
#include "win.h"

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
    char err[256];
    Shot s;
    if (shot_take(p, &s, err, sizeof(err)) != 0) {
        result_fail_msg(out, err);
        return 0;
    }

    size_t b64len = ((s.size + 2) / 3) * 4;
    char *buf = (char *)malloc(b64len + 1);
    if (!buf) {
        shot_free(&s);
        return -1;
    }
    b64_encode(s.bgra, s.size, buf);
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
    jsb_str(out, "bgra");
    jsb_char(out, ',');
    jsb_kv_start(out, "data");
    jsb_str(out, buf);
    jsb_obj_close(out);

    free(buf);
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
    const char *title = json_as_str(json_get(p, "title"));
    if (!title) {
        result_fail(out);
        return 0;
    }
    char err[256];
    if (wnd_focus_title(title, err, sizeof(err)) != 0) {
        result_fail_msg(out, err);
        return 0;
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