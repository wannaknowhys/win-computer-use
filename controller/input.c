#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

#include "input.h"

/* UTF-8 (wire) -> UTF-16 (Win32). Caller frees. NULL on failure.
   (Same shape as win.c's helper; input.c must not depend on win.h.) */
static wchar_t *utf8_to_wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

/* 0 = absolute, 1 = relative */
static int g_mode = 0;
static int g_dry = 0;

void input_set_dry(int dry) {
    g_dry = dry;
}

static INPUT g_last_mouse;
static int g_have_last_mouse = 0;

/* Dry-mode keyboard history: the first KEY_HIST_N keyboard INPUTs seen,
   so selftest can assert the exact events key_type produces (scan codes
   and KEYEVENTF_UNICODE) without injecting real input. */
#define KEY_HIST_N 256
static INPUT g_key_hist[KEY_HIST_N];
static int g_key_hist_n = 0;

static UINT si(INPUT *in) {
    if (g_dry) {
        /* Test hook: remember INPUTs so selftest can assert them
           without injecting real input. */
        if (in->type == INPUT_MOUSE) {
            g_last_mouse = *in;
            g_have_last_mouse = 1;
        } else if (in->type == INPUT_KEYBOARD && g_key_hist_n < KEY_HIST_N) {
            g_key_hist[g_key_hist_n++] = *in;
        }
        return 1;
    }
    return SendInput(1, in, sizeof(*in));
}

/* Dry-mode keyboard history readers (selftest-only). */
int input_key_event_count(void) {
    return g_key_hist_n;
}

int input_key_event(int idx, unsigned short *scan, unsigned long *flags, unsigned short *vk) {
    if (idx < 0 || idx >= g_key_hist_n) return -1;
    if (scan) *scan = g_key_hist[idx].ki.wScan;
    if (flags) *flags = (unsigned long)g_key_hist[idx].ki.dwFlags;
    if (vk) *vk = g_key_hist[idx].ki.wVk;
    return 0;
}

/* dwFlags of the last mouse INPUT seen in dry mode, 0 if none.
   Selftest-only; production code never reads it. */
unsigned long input_last_mouse_flags(void) {
    return g_have_last_mouse ? (unsigned long)g_last_mouse.mi.dwFlags : 0;
}

int input_mode_set(const char *mode) {
    if (!mode) return -1;
    if (strcmp(mode, "absolute") == 0) g_mode = 0;
    else if (strcmp(mode, "relative") == 0) g_mode = 1;
    else return -1;
    return 0;
}

int input_mode_is_relative(void) {
    return g_mode;
}

static void send_mouse_move(int flags, int dx, int dy) {
    INPUT in;
    memset(&in, 0, sizeof(in));
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = (DWORD)flags | MOUSEEVENTF_MOVE;
    if (flags & MOUSEEVENTF_ABSOLUTE) {
        /* VIRTUALDESK is required: without it the 0..65535 range maps
           onto the PRIMARY monitor only (MSDN, MOUSEINPUT), so a
           virtual-desktop coordinate on a second monitor lands on the
           primary instead. The normalization below already uses the
           virtual screen; this flag makes Windows honor it. */
        in.mi.dwFlags |= MOUSEEVENTF_VIRTUALDESK;
        long vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        long vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        long vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        long vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        signed long long nx = (signed long long)(dx - vx) * 65535 / (vw > 1 ? (vw - 1) : 1);
        signed long long ny = (signed long long)(dy - vy) * 65535 / (vh > 1 ? (vh - 1) : 1);
        if (nx < 0) nx = 0;
        if (ny < 0) ny = 0;
        if (nx > 65535) nx = 65535;
        if (ny > 65535) ny = 65535;
        in.mi.dx = (DWORD)nx;
        in.mi.dy = (DWORD)ny;
    } else {
        in.mi.dx = dx;
        in.mi.dy = dy;
    }
    si(&in);
}

int input_move_absolute(int x, int y) {
    send_mouse_move(MOUSEEVENTF_ABSOLUTE, x, y);
    return 0;
}

int input_move_relative(int dx, int dy) {
    send_mouse_move(0, dx, dy);
    return 0;
}

int input_recenter(int x, int y) {
    return input_move_absolute(x, y);
}

int input_button(int button, int down) {
    DWORD f;
    switch (button) {
    case 0: f = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP; break;
    case 1: f = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP; break;
    case 2: f = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP; break;
    default: return -1;
    }
    INPUT in;
    memset(&in, 0, sizeof(in));
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = f;
    return si(&in) == 1 ? 0 : -1;
}

int input_wheel(int delta) {
    INPUT in;
    memset(&in, 0, sizeof(in));
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_WHEEL;
    in.mi.mouseData = (DWORD)(WORD)(SHORT)delta;
    return si(&in) == 1 ? 0 : -1;
}

/* --- keyboard --- */

static int vk_is_extended(int vk) {
    switch (vk) {
    case VK_RCONTROL: case VK_RMENU:
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
    case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
    case VK_INSERT: case VK_DELETE:
    case VK_LWIN: case VK_RWIN:
        return 1;
    default:
        return 0;
    }
}

int input_key(int vk, int down) {
    INPUT in;
    memset(&in, 0, sizeof(in));
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = 0;
    in.ki.wScan = (WORD)MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC);
    in.ki.dwFlags = KEYEVENTF_SCANCODE;
    if (vk_is_extended(vk)) in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    if (!down) in.ki.dwFlags |= KEYEVENTF_KEYUP;
    return si(&in) == 1 ? 0 : -1;
}

typedef struct {
    const char *name;
    int vk;
} KeyName;

static const KeyName g_names[] = {
    {"ctrl", VK_CONTROL}, {"control", VK_CONTROL}, {"lctrl", VK_LCONTROL}, {"rctrl", VK_RCONTROL},
    {"shift", VK_SHIFT}, {"lshift", VK_LSHIFT}, {"rshift", VK_RSHIFT},
    {"alt", VK_MENU}, {"lalt", VK_LMENU}, {"ralt", VK_RMENU},
    {"win", VK_LWIN}, {"lwin", VK_LWIN}, {"rwin", VK_RWIN},
    {"enter", VK_RETURN}, {"return", VK_RETURN}, {"esc", VK_ESCAPE}, {"escape", VK_ESCAPE},
    {"tab", VK_TAB}, {"space", VK_SPACE}, {"backspace", VK_BACK}, {"bs", VK_BACK},
    {"delete", VK_DELETE}, {"del", VK_DELETE}, {"insert", VK_INSERT}, {"ins", VK_INSERT},
    {"home", VK_HOME}, {"end", VK_END}, {"pageup", VK_PRIOR}, {"pgup", VK_PRIOR},
    {"pagedown", VK_NEXT}, {"pgdn", VK_NEXT},
    {"left", VK_LEFT}, {"right", VK_RIGHT}, {"up", VK_UP}, {"down", VK_DOWN},
    {"capslock", VK_CAPITAL}, {"caps", VK_CAPITAL},
    {"numlock", VK_NUMLOCK}, {"scrolllock", VK_SCROLL},
    {NULL, 0}
};

static int resolve_key(const char *name, int *vk, int *shift) {
    if (!name || !name[0]) return -1;
    *shift = 0;

    if (name[0] == 'f' && isdigit((unsigned char)name[1])) {
        int n = atoi(name + 1);
        if (n >= 1 && n <= 24) {
            *vk = VK_F1 + n - 1;
            return 0;
        }
        return -1;
    }
    /* Single-character key name: decode the one UTF-8 character and ask
       the layout with VkKeyScanW. ASCII names behave exactly as before;
       a non-ASCII character now consults the layout instead of being
       truncated to a single byte. */
    {
        wchar_t *w = utf8_to_wide(name);
        if (w && w[0] && !w[1] && !iswspace(w[0])) {
            SHORT r = VkKeyScanW(w[0]);
            free(w);
            if (r == -1) return -1;
            *vk = r & 0xff;
            *shift = (r >> 8) & 1;
            return 0;
        }
        free(w);
    }
    for (const KeyName *k = g_names; k->name; k++) {
        if (strcmp(k->name, name) == 0) {
            *vk = k->vk;
            return 0;
        }
    }
    return -1;
}

int input_press(const char *name) {
    int vk, shift;
    if (resolve_key(name, &vk, &shift) != 0) return -1;
    if (shift) input_key(VK_SHIFT, 1);
    input_key(vk, 1);
    input_key(vk, 0);
    if (shift) input_key(VK_SHIFT, 0);
    return 0;
}

int input_key2(const char *name, int down) {
    int vk, shift;
    if (resolve_key(name, &vk, &shift) != 0) return -1;
    if (down) {
        if (shift) input_key(VK_SHIFT, 1);
        input_key(vk, 1);
    } else {
        input_key(vk, 0);
        if (shift) input_key(VK_SHIFT, 0);
    }
    return 0;
}

int input_combo(const char *const *names, int count) {
    if (count < 1 || count > 16) return -1;
    int vks[16], shifts[16];
    for (int i = 0; i < count; i++) {
        if (resolve_key(names[i], &vks[i], &shifts[i]) != 0) return -1;
    }
    for (int i = 0; i < count - 1; i++) input_key(vks[i], 1);
    if (shifts[count - 1]) input_key(VK_SHIFT, 1);
    input_key(vks[count - 1], 1);
    input_key(vks[count - 1], 0);
    if (shifts[count - 1]) input_key(VK_SHIFT, 0);
    for (int i = count - 2; i >= 0; i--) input_key(vks[i], 0);
    return 0;
}

/* Type text as Unicode: each UTF-16 code unit becomes one
   KEYEVENTF_UNICODE down/up pair (wVk=0, wScan=unit). This bypasses the
   keyboard layout entirely, so any character the target app can render
   can be typed (Chinese included); astral characters are sent as their
   two surrogate units. '\n' -> Enter, '\t' -> Tab, '\r' is skipped
   (the '\n' of a CRLF pair still types Enter). */
int input_type(const char *text) {
    if (!text) return -1;
    wchar_t *w = utf8_to_wide(text);
    if (!w) return -1; /* invalid UTF-8 */
    for (int i = 0; w[i]; i++) {
        wchar_t c = w[i];
        if (c == L'\n') {
            input_press("enter");
            continue;
        }
        if (c == L'\t') {
            input_press("tab");
            continue;
        }
        if (c == L'\r') continue;
        INPUT in;
        memset(&in, 0, sizeof(in));
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = 0;
        in.ki.wScan = (WORD)c;
        in.ki.dwFlags = KEYEVENTF_UNICODE;
        si(&in);
        in.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        si(&in);
    }
    free(w);
    return 0;
}