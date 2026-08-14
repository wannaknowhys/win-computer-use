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
#include <stdbool.h>

#include "json.h"
#include "capture.h"

static void clamp_region(int vx, int vy, int vw, int vh, int *x, int *y, int *w, int *h) {
    int x0 = *x, y0 = *y, x1 = *x + *w, y1 = *y + *h;
    if (x0 < vx) x0 = vx;
    if (y0 < vy) y0 = vy;
    if (x1 > vx + vw) x1 = vx + vw;
    if (y1 > vy + vh) y1 = vy + vh;
    *x = x0;
    *y = y0;
    *w = x1 - x0;
    *h = y1 - y0;
}

static int shot_grab(int x, int y, int w, int h, Shot *s) {
    if (w <= 0 || h <= 0 || (unsigned long)w * (unsigned long)h > (256u * 1024u * 1024u) / 4)
        return -1;

    s->bgra = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    if (!s->bgra) return -1;

    HDC dc = GetDC(NULL);
    if (!dc) {
        free(s->bgra);
        s->bgra = NULL;
        return -1;
    }
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    if (!mem || !bmp) {
        if (mem) DeleteDC(mem);
        if (bmp) DeleteObject(bmp);
        ReleaseDC(NULL, dc);
        free(s->bgra);
        s->bgra = NULL;
        return -1;
    }
    HGDIOBJ old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, w, h, dc, x, y, SRCCOPY | CAPTUREBLT);

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; /* top-down */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    int got = GetDIBits(mem, bmp, 0, h, s->bgra, &bmi, DIB_RGB_COLORS);

    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(NULL, dc);

    if (!got) {
        free(s->bgra);
        s->bgra = NULL;
        return -1;
    }
    s->x = x;
    s->y = y;
    s->w = w;
    s->h = h;
    s->size = (size_t)w * (size_t)h * 4;
    return 0;
}

int shot_take(const JsonValue *params, Shot *s, char *errbuf, size_t errsz) {
    memset(s, 0, sizeof(*s));

    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);

    const char *scope = json_as_str(json_get(params, "scope"));
    bool region_mode = scope && strcmp(scope, "region") == 0;

    int rx = vx, ry = vy, rw = vw, rh = vh;
    if (scope && strcmp(scope, "window") == 0) {
        snprintf(errbuf, errsz, "window capture not implemented yet");
        return -1;
    }
    if (region_mode) {
        const JsonValue *r = json_get(params, "region");
        if (!json_is_obj(r)) {
            snprintf(errbuf, errsz, "region scope requires a region object");
            return -1;
        }
        double d;
        if (json_as_num(json_get(r, "x"), &d) == 0) rx = (int)d;
        if (json_as_num(json_get(r, "y"), &d) == 0) ry = (int)d;
        if (json_as_num(json_get(r, "w"), &d) == 0) rw = (int)d;
        if (json_as_num(json_get(r, "h"), &d) == 0) rh = (int)d;
        if (rw <= 0 || rh <= 0) {
            snprintf(errbuf, errsz, "region requires w,h > 0");
            return -1;
        }
        clamp_region(vx, vy, vw, vh, &rx, &ry, &rw, &rh);
        if (rw <= 0 || rh <= 0) {
            snprintf(errbuf, errsz, "region is outside the visible screen");
            return -1;
        }
    }

    if (shot_grab(rx, ry, rw, rh, s) != 0) {
        snprintf(errbuf, errsz, "capture failed (last error %lu)", (unsigned long)GetLastError());
        return -1;
    }
    return 0;
}

void shot_free(Shot *s) {
    if (s->bgra) free(s->bgra);
    s->bgra = NULL;
    s->size = 0;
}

size_t b64_encode(const unsigned char *in, size_t n, char *out) {
    static const char tbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        unsigned b0 = in[i];
        unsigned b1 = i + 1 < n ? in[i + 1] : 0;
        unsigned b2 = i + 2 < n ? in[i + 2] : 0;
        out[o++] = tbl[b0 >> 2];
        out[o++] = tbl[((b0 & 3) << 4) | (b1 >> 4)];
        out[o++] = i + 1 < n ? tbl[((b1 & 15) << 2) | (b2 >> 6)] : '=';
        out[o++] = i + 2 < n ? tbl[b2 & 63] : '=';
    }
    return o;
}