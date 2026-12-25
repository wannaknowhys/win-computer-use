#include "cu.h"

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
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

int shot_encode_png(const Shot *s, unsigned char **out_png, size_t *out_len,
                    char *errbuf, size_t errsz) {
    *out_png = NULL;
    *out_len = 0;

    if (!s || !s->bgra || s->w <= 0 || s->h <= 0) {
        snprintf(errbuf, errsz, "invalid shot buffer for PNG encoding");
        return -1;
    }

    size_t pixel_count = (size_t)s->w * (size_t)s->h;
    if (s->size < pixel_count * 4) {
        snprintf(errbuf, errsz, "shot buffer truncated for PNG encoding");
        return -1;
    }

    /* Pack 32-bit GDI BGRX pixels into opaque 24-bit BGR so WIC emits an
       opaque 24-bit PNG without alpha artifacts and with smaller payload size. */
    size_t stride = (size_t)s->w * 3;
    size_t bgr_size = stride * (size_t)s->h;
    if (stride > 0xFFFFFFFFu || bgr_size > 0xFFFFFFFFu) {
        snprintf(errbuf, errsz, "image dimensions exceed WIC stride limits");
        return -1;
    }

    unsigned char *bgr = (unsigned char *)malloc(bgr_size);
    if (!bgr) {
        snprintf(errbuf, errsz, "out of memory allocating BGR buffer");
        return -1;
    }
    const unsigned char *src = s->bgra;
    unsigned char *dst = bgr;
    for (size_t i = 0; i < pixel_count; i++) {
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        src += 4;
        dst += 3;
    }

    int rc = -1;
    int com_init = 0;
    IWICImagingFactory *factory = NULL;
    IStream *stream = NULL;
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    HGLOBAL hmem = NULL;

    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (hr == S_OK || hr == S_FALSE) {
        com_init = 1;
    } else if (hr != RPC_E_CHANGED_MODE) {
        snprintf(errbuf, errsz, "CoInitializeEx failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IWICImagingFactory, (void **)&factory);
    if (FAILED(hr)) {
        snprintf(errbuf, errsz, "WIC factory creation failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = CreateStreamOnHGlobal(NULL, TRUE, &stream);
    if (FAILED(hr)) {
        snprintf(errbuf, errsz, "CreateStreamOnHGlobal failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = IWICImagingFactory_CreateEncoder(factory, &GUID_ContainerFormatPng, NULL, &encoder);
    if (FAILED(hr)) {
        snprintf(errbuf, errsz, "WIC PNG encoder creation failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = IWICBitmapEncoder_Initialize(encoder, stream, WICBitmapEncoderNoCache);
    if (FAILED(hr)) {
        snprintf(errbuf, errsz, "WIC encoder initialize failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = IWICBitmapEncoder_CreateNewFrame(encoder, &frame, NULL);
    if (FAILED(hr)) {
        snprintf(errbuf, errsz, "WIC CreateNewFrame failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = IWICBitmapFrameEncode_Initialize(frame, NULL);
    if (FAILED(hr)) {
        snprintf(errbuf, errsz, "WIC frame initialize failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = IWICBitmapFrameEncode_SetSize(frame, (UINT)s->w, (UINT)s->h);
    if (FAILED(hr)) {
        snprintf(errbuf, errsz, "WIC SetSize failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    hr = IWICBitmapFrameEncode_SetPixelFormat(frame, &fmt);
    if (FAILED(hr) || !IsEqualGUID(&fmt, &GUID_WICPixelFormat24bppBGR)) {
        snprintf(errbuf, errsz, "WIC rejected 24bppBGR format (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = IWICBitmapFrameEncode_WritePixels(frame, (UINT)s->h, (UINT)stride, (UINT)bgr_size, bgr);
    if (FAILED(hr)) {
        snprintf(errbuf, errsz, "WIC WritePixels failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = IWICBitmapFrameEncode_Commit(frame);
    if (FAILED(hr)) {
        snprintf(errbuf, errsz, "WIC frame commit failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = IWICBitmapEncoder_Commit(encoder);
    if (FAILED(hr)) {
        snprintf(errbuf, errsz, "WIC encoder commit failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    STATSTG stat;
    memset(&stat, 0, sizeof(stat));
    hr = IStream_Stat(stream, &stat, STATFLAG_NONAME);
    if (FAILED(hr) || stat.cbSize.QuadPart == 0) {
        snprintf(errbuf, errsz, "WIC stream stat failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    hr = GetHGlobalFromStream(stream, &hmem);
    if (FAILED(hr) || !hmem) {
        snprintf(errbuf, errsz, "GetHGlobalFromStream failed (0x%08lx)", (unsigned long)hr);
        goto cleanup;
    }

    size_t png_len = (size_t)stat.cbSize.QuadPart;
    void *locked = GlobalLock(hmem);
    if (!locked) {
        snprintf(errbuf, errsz, "GlobalLock failed on PNG stream");
        goto cleanup;
    }

    unsigned char *png_copy = (unsigned char *)malloc(png_len);
    if (!png_copy) {
        GlobalUnlock(hmem);
        snprintf(errbuf, errsz, "out of memory copying PNG buffer");
        goto cleanup;
    }
    memcpy(png_copy, locked, png_len);
    GlobalUnlock(hmem);

    *out_png = png_copy;
    *out_len = png_len;
    rc = 0;

cleanup:
    if (frame) IWICBitmapFrameEncode_Release(frame);
    if (encoder) IWICBitmapEncoder_Release(encoder);
    if (stream) IStream_Release(stream);
    if (factory) IWICImagingFactory_Release(factory);
    if (com_init) CoUninitialize();
    free(bgr);
    return rc;
}
