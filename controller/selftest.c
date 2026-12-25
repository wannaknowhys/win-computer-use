#include "cu.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "json.h"
#include "rpc.h"
#include "input.h"

/* Compile-time proof that this TU is built Unicode: cu.h must define
   UNICODE/_UNICODE before <windows.h>. If the include is ever dropped,
   this fires instead of silently mapping generic-text APIs to A. */
#if !defined(UNICODE) || !defined(_UNICODE)
#error "cu.h must be included before <windows.h> (UNICODE/_UNICODE)"
#endif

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
    check("capture-region-png",
          "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"capture\",\"params\":{\"scope\":\"region\",\"region\":{\"x\":0,\"y\":0,\"w\":64,\"h\":48}}}",
          "\"format\":\"png\",\"data\":\"iVBORw0KGgo");
    check("capture-region-bgra",
          "{\"jsonrpc\":\"2.0\",\"id\":91,\"method\":\"capture\",\"params\":{\"scope\":\"region\",\"format\":\"bgra\",\"region\":{\"x\":0,\"y\":0,\"w\":8,\"h\":8}}}",
          "\"format\":\"bgra\"");
    check("capture-bad-format",
          "{\"jsonrpc\":\"2.0\",\"id\":92,\"method\":\"capture\",\"params\":{\"scope\":\"region\",\"format\":\"jpeg\",\"region\":{\"x\":0,\"y\":0,\"w\":8,\"h\":8}}}",
          "\"ok\":false");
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
    /* window_list entries now carry the full record (class/pid/rect). */
    check("window-list-fields", "{\"jsonrpc\":\"2.0\",\"id\":32,\"method\":\"window_list\",\"params\":{}}",
          "\"class\":");
    check("window-list-rect", "{\"jsonrpc\":\"2.0\",\"id\":33,\"method\":\"window_list\",\"params\":{}}",
          "\"rect\":{");
    /* Invalid hwnd: JSON-RPC -32000 naming the hwnd (never touches a window). */
    check("window-info-bad", "{\"jsonrpc\":\"2.0\",\"id\":34,\"method\":\"window_info\",\"params\":{\"hwnd\":0}}",
          "\"error\":{\"code\":-32000");
    check("window-info-bad-msg", "{\"jsonrpc\":\"2.0\",\"id\":35,\"method\":\"window_info\",\"params\":{\"hwnd\":0}}",
          "unknown hwnd 0");
    check("window-find-none", "{\"jsonrpc\":\"2.0\",\"id\":36,\"method\":\"window_find\",\"params\":{\"title\":\"__no_such_window_zzz__\"}}",
          "\"result\":[]");
    check("window-focus-hwnd-bad", "{\"jsonrpc\":\"2.0\",\"id\":37,\"method\":\"window_focus\",\"params\":{\"hwnd\":0}}",
          "\"ok\":false");
    check("window-move-hwnd-bad", "{\"jsonrpc\":\"2.0\",\"id\":38,\"method\":\"window_move\",\"params\":{\"hwnd\":0,\"x\":0,\"y\":0}}",
          "\"error\":{\"code\":-32000");
    check("window-close-hwnd-bad", "{\"jsonrpc\":\"2.0\",\"id\":39,\"method\":\"window_close\",\"params\":{\"hwnd\":0}}",
          "\"error\":{\"code\":-32000");
    check("clipboard-bad-type", "{\"jsonrpc\":\"2.0\",\"id\":28,\"method\":\"clipboard_set\",\"params\":{}}",
          "\"ok\":false");
    check("unicode-str", "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"screen_info\",\"params\":{}}",
          "\"jsonrpc\":\"2.0\"");

    {   /* key_type "a": one KEYEVENTF_UNICODE down/up pair, scan 'a' */
        int base = input_key_event_count();
        check("key-type-ascii", "{\"jsonrpc\":\"2.0\",\"id\":29,\"method\":\"key_type\",\"params\":{\"text\":\"a\"}}",
              "\"ok\":true");
        int n = input_key_event_count() - base;
        unsigned short s0 = 0, s1 = 0, v0 = 0, v1 = 0;
        unsigned long f0 = 0, f1 = 0;
        int ok = n == 2
            && input_key_event(base + 0, &s0, &f0, &v0) == 0
            && input_key_event(base + 1, &s1, &f1, &v1) == 0
            && s0 == 'a' && s1 == 'a' && v0 == 0 && v1 == 0
            && f0 == KEYEVENTF_UNICODE
            && f1 == (KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
        printf("%-8s %-20s ->  events=%d scan=0x%04x/0x%04x flags=0x%08lx/0x%08lx\n",
               ok ? "PASS" : "FAIL", "key-type-unicode-a", n, s0, s1, f0, f1);
        if (!ok) g_fail++;
    }
    {   /* key_type U+4F60 U+597D: 2 units x down/up = 4 events.
           JSON \u escapes keep this C source ASCII-only. */
        int base = input_key_event_count();
        check("key-type-unicode", "{\"jsonrpc\":\"2.0\",\"id\":30,\"method\":\"key_type\",\"params\":{\"text\":\"\\u4f60\\u597d\"}}",
              "\"ok\":true");
        int n = input_key_event_count() - base;
        unsigned short s[4] = {0, 0, 0, 0}, v[4] = {0, 0, 0, 0};
        unsigned long f[4] = {0, 0, 0, 0};
        int ok = n == 4;
        for (int i = 0; ok && i < 4; i++)
            ok = input_key_event(base + i, &s[i], &f[i], &v[i]) == 0;
        ok = ok && s[0] == 0x4F60 && s[1] == 0x4F60 && s[2] == 0x597D && s[3] == 0x597D
            && v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 0
            && f[0] == KEYEVENTF_UNICODE && f[1] == (KEYEVENTF_UNICODE | KEYEVENTF_KEYUP)
            && f[2] == KEYEVENTF_UNICODE && f[3] == (KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
        printf("%-8s %-20s ->  events=%d scans=0x%04x/0x%04x/0x%04x/0x%04x\n",
               ok ? "PASS" : "FAIL", "key-type-unicode", n, s[0], s[1], s[2], s[3]);
        if (!ok) g_fail++;
    }
    {   /* key_type U+1F600 (astral): surrogate pair D83D DE00, 4 events */
        int base = input_key_event_count();
        check("key-type-astral", "{\"jsonrpc\":\"2.0\",\"id\":31,\"method\":\"key_type\",\"params\":{\"text\":\"\\uD83D\\uDE00\"}}",
              "\"ok\":true");
        int n = input_key_event_count() - base;
        unsigned short s[4] = {0, 0, 0, 0};
        unsigned long f[4] = {0, 0, 0, 0};
        int ok = n == 4;
        for (int i = 0; ok && i < 4; i++)
            ok = input_key_event(base + i, &s[i], &f[i], NULL) == 0;
        ok = ok && s[0] == 0xD83D && s[1] == 0xD83D && s[2] == 0xDE00 && s[3] == 0xDE00
            && f[0] == KEYEVENTF_UNICODE && f[1] == (KEYEVENTF_UNICODE | KEYEVENTF_KEYUP)
            && f[2] == KEYEVENTF_UNICODE && f[3] == (KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
        printf("%-8s %-20s ->  events=%d scans=0x%04x/0x%04x/0x%04x/0x%04x\n",
               ok ? "PASS" : "FAIL", "key-type-astral", n, s[0], s[1], s[2], s[3]);
        if (!ok) g_fail++;
    }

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