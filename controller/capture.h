#ifndef CU_CAPTURE_H
#define CU_CAPTURE_H

#include "json.h"

typedef struct {
    int x, y, w, h;
    unsigned char *bgra;
    size_t size; /* w*h*4 */
} Shot;

/* Capture from params { scope, region{x,y,w,h}, window? }.
   Returns 0 on success, -1 on error (errbuf filled). */
int shot_take(const JsonValue *params, Shot *s, char *errbuf, size_t errsz);
void shot_free(Shot *s);

/* Encode captured BGRA pixels to an opaque 24-bit PNG in memory via Windows WIC.
   Caller owns *out_png (free()). Returns 0 on success, -1 on error (errbuf filled). */
int shot_encode_png(const Shot *s, unsigned char **out_png, size_t *out_len,
                    char *errbuf, size_t errsz);

/* base64 encode; returns bytes written (without NUL). */
size_t b64_encode(const unsigned char *in, size_t n, char *out);

#endif
