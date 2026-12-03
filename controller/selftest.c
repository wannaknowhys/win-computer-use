#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "json.h"
#include "rpc.h"
#include "input.h"

static int g_fail = 0;

static void check(const char *name, const char *req, const char *expect_substr) {
    Jsb out;
    jsb_init(&out);
    rpc_handle_frame(req, strlen(req), &out);
    const char *perr = NULL;
    JsonValue *parsed = json_parse(out.buf, out.len, &perr);
    int valid = parsed != NULL;
    json_free(parsed);
    int ok = valid && strstr(out.buf, expect_substr) != NULL;
    printf("%-8s %-20s ->  %.120s\n", ok ? "PASS" : "FAIL", name, out.buf);
    if (!valid) {
        printf("        NOT VALID JSON: %s\n", perr ? perr : "?");
        g_fail++;
    } else if (!ok) {
        printf("        expected substring: %s\n", expect_substr);
        g_fail++;
    }
    jsb_free(&out);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    input_set_dry(1);
    SetProcessDPIAware();

    check("ping", "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":{}}",
          "\"result\":\"pong\"");
    check("unknown-method",
          "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"nope\",\"params\":{}}",
          "\"error\":{\"code\":-32601");
    check("screen_info", "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"screen_info\",\"params\":{}}",
          "\"result\":{\"width\":");
    check("mouse_pos", "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"mouse_pos\",\"params\":{}}",
          "\"result\":{\"x\":");
    check("bad-json", "this is not json", "\"error\":{\"code\":-32700");
    check("missing-method", "{\"jsonrpc\":\"2.0\",\"id\":5,\"params\":{}}",
          "\"error\":{\"code\":-32600");
    check("string-id", "{\"jsonrpc\":\"2.0\",\"id\":\"abc\",\"method\":\"ping\",\"params\":{}}",
          "\"id\":\"abc\"");
    check("capture-screen",
          "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"capture\",\"params\":{\"scope\":\"screen\"}}",
          "\"ok\":true");
    check("capture-region-ok",
          "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"capture\",\"params\":{\"scope\":\"region\",\"region\":{\"x\":0,\"y\":0,\"w\":64,\"h\":48}}}",
          "\"width\":64");
    check("capture-bad-region",
          "{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"capture\",\"params\":{\"scope\":\"region\",\"region\":{\"x\":0,\"y\":0,\"w\":0,\"h\":0}}}",
          "\"ok\":false");
    check("mode-set", "{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"mode_set\",\"params\":{\"mode\":\"absolute\"}}",
          "\"ok\":true");
    check("mode-set-bad", "{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"mode_set\",\"params\":{\"mode\":\"spaces\"}}",
          "\"ok\":false");
    check("mouse-move", "{\"jsonrpc\":\"2.0\",\"id\":13,\"method\":\"mouse_move\",\"params\":{\"x\":640,\"y\":360}}",
          "\"ok\":true");
    {   /* absolute move must span the whole virtual desktop, not just primary */
        unsigned long f = input_last_mouse_flags();
        unsigned long want = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
        int ok = (f & want) == want;
        printf("%-8s %-20s ->  flags=0x%08lx\n", ok ? "PASS" : "FAIL", "mouse-move-vdesk", f);
        if (!ok) g_fail++;
    }
    check("mouse-move-bad", "{\"jsonrpc\":\"2.0\",\"id\":14,\"method\":\"mouse_move\",\"params\":{}}",
          "\"ok\":false");
    check("mouse-delta", "{\"jsonrpc\":\"2.0\",\"id\":15,\"method\":\"mouse_move_delta\",\"params\":{\"dx\":10,\"dy\":-5}}",
          "\"ok\":true");
    {   /* relative move must stay relative: no ABSOLUTE, no VIRTUALDESK */
        unsigned long f = input_last_mouse_flags();
        int ok = (f & (MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK)) == 0
              && (f & MOUSEEVENTF_MOVE) != 0;
        printf("%-8s %-20s ->  flags=0x%08lx\n", ok ? "PASS" : "FAIL", "mouse-delta-rel", f);
        if (!ok) g_fail++;
    }
    check("mouse-click", "{\"jsonrpc\":\"2.0\",\"id\":16,\"method\":\"mouse_click\",\"params\":{\"button\":\"left\",\"x\":640,\"y\":360}}",
          "\"ok\":true");
    check("mouse-click-bad", "{\"jsonrpc\":\"2.0\",\"id\":17,\"method\":\"mouse_click\",\"params\":{\"button\":\"xbutton\"}}",
          "\"ok\":false");
    check("mouse-drag", "{\"jsonrpc\":\"2.0\",\"id\":18,\"method\":\"mouse_drag\",\"params\":{\"x1\":100,\"y1\":100,\"x2\":200,\"y2\":200}}",
          "\"ok\":true");
    check("mouse-wheel", "{\"jsonrpc\":\"2.0\",\"id\":19,\"method\":\"mouse_wheel\",\"params\":{\"delta\":120}}",
          "\"ok\":true");
    check("key-press", "{\"jsonrpc\":\"2.0\",\"id\":20,\"method\":\"key_press\",\"params\":{\"key\":\"a\"}}",
          "\"ok\":true");
    check("key-press-bad", "{\"jsonrpc\":\"2.0\",\"id\":21,\"method\":\"key_press\",\"params\":{\"key\":\"zzz\"}}",
          "\"ok\":false");
    check("key-combo", "{\"jsonrpc\":\"2.0\",\"id\":22,\"method\":\"key_combo\",\"params\":{\"keys\":[\"ctrl\",\"a\"]}}",
          "\"ok\":true");
    check("key-type", "{\"jsonrpc\":\"2.0\",\"id\":23,\"method\":\"key_type\",\"params\":{\"text\":\"hello\"}}",
          "\"ok\":true");
    check("window-list", "{\"jsonrpc\":\"2.0\",\"id\":24,\"method\":\"window_list\",\"params\":{}}",
          "[");
    check("foreground", "{\"jsonrpc\":\"2.0\",\"id\":25,\"method\":\"foreground\",\"params\":{}}",
          "\"title\":");
    check("health", "{\"jsonrpc\":\"2.0\",\"id\":26,\"method\":\"health\",\"params\":{}}",
          "\"session_id\":");
    check("window-focus-bad", "{\"jsonrpc\":\"2.0\",\"id\":27,\"method\":\"window_focus\",\"params\":{\"title\":\"__no_such_window_zzz__\"}}",
          "\"ok\":false");
    check("clipboard-bad-type", "{\"jsonrpc\":\"2.0\",\"id\":28,\"method\":\"clipboard_set\",\"params\":{}}",
          "\"ok\":false");
    check("unicode-str", "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"screen_info\",\"params\":{}}",
          "\"jsonrpc\":\"2.0\"");

    Jsb si;
    jsb_init(&si);
    const char *req =
        "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"screen_info\",\"params\":{}}";
    rpc_handle_frame(req, strlen(req), &si);
    printf("screen_info full: %s\n", si.buf);
    jsb_free(&si);

    printf(g_fail ? "\nSOME TESTS FAILED (%d)\n" : "\nALL PASS\n", g_fail);
    return g_fail ? 1 : 0;
}