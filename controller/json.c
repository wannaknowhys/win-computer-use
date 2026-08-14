#include "json.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <ctype.h>

/* ================= parse ================= */

typedef struct {
    const char *p;
    const char *e;
} Parser;

static JsonValue *vv_new(int type) {
    JsonValue *v = (JsonValue *)calloc(1, sizeof(JsonValue));
    if (v) v->type = type;
    return v;
}

void json_free(JsonValue *v) {
    if (!v) return;
    if (v->s) free(v->s);
    for (size_t i = 0; i < v->nm; i++) {
        free(v->m[i].key);
        json_free(v->m[i].val);
    }
    free(v->m);
    for (size_t i = 0; i < v->na; i++) json_free(v->a[i]);
    free(v->a);
    free(v);
}

static void jp_ws(Parser *j) {
    while (j->p < j->e) {
        char c = *j->p;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') j->p++;
        else break;
    }
}

static void append_utf8(Jsb *b, unsigned cp) {
    if (cp < 0x80) {
        jsb_char(b, (char)cp);
    } else if (cp < 0x800) {
        jsb_char(b, (char)(0xC0 | (cp >> 6)));
        jsb_char(b, (char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        jsb_char(b, (char)(0xE0 | (cp >> 12)));
        jsb_char(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
        jsb_char(b, (char)(0x80 | (cp & 0x3F)));
    } else {
        jsb_char(b, (char)(0xF0 | (cp >> 18)));
        jsb_char(b, (char)(0x80 | ((cp >> 12) & 0x3F)));
        jsb_char(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
        jsb_char(b, (char)(0x80 | (cp & 0x3F)));
    }
}

static int jp_hex4(const char *s, unsigned *out) {
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return -1;
    }
    *out = v;
    return 0;
}

static int jp_string(Parser *j, char **out, size_t *outlen) {
    const char *p = j->p;
    if (p >= j->e || *p != '"') return -1;
    p++;
    Jsb sb;
    jsb_init(&sb);
    while (p < j->e) {
        unsigned char c = (unsigned char)*p++;
        if (c == '"') {
            *out = sb.buf;
            *outlen = sb.len;
            j->p = p;
            return 0;
        }
        if (c == '\\') {
            if (p >= j->e) break;
            unsigned char e = (unsigned char)*p++;
            switch (e) {
            case '"': jsb_char(&sb, '"'); break;
            case '\\': jsb_char(&sb, '\\'); break;
            case '/': jsb_char(&sb, '/'); break;
            case 'b': jsb_char(&sb, '\b'); break;
            case 'f': jsb_char(&sb, '\f'); break;
            case 'n': jsb_char(&sb, '\n'); break;
            case 'r': jsb_char(&sb, '\r'); break;
            case 't': jsb_char(&sb, '\t'); break;
            case 'u': {
                if (p + 4 > j->e) { jsb_free(&sb); return -1; }
                unsigned cp;
                if (jp_hex4(p, &cp) != 0) { jsb_free(&sb); return -1; }
                p += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= j->e &&
                    p[0] == '\\' && p[1] == 'u') {
                    unsigned lo;
                    if (jp_hex4(p + 2, &lo) == 0 && lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        p += 6;
                    }
                }
                append_utf8(&sb, cp);
                break;
            }
            default:
                jsb_free(&sb);
                return -1;
            }
        } else {
            jsb_char(&sb, (char)c);
        }
    }
    jsb_free(&sb);
    return -1;
}

static int jp_number(Parser *j, JsonValue *v) {
    const char *p = j->p;
    const char *start = p;
    int isdbl = 0;
    if (p < j->e && (*p == '-' || *p == '+')) p++;
    while (p < j->e && isdigit((unsigned char)*p)) p++;
    if (p < j->e && *p == '.') {
        isdbl = 1;
        p++;
        while (p < j->e && isdigit((unsigned char)*p)) p++;
    }
    if (p < j->e && (*p == 'e' || *p == 'E')) {
        isdbl = 1;
        p++;
        if (p < j->e && (*p == '+' || *p == '-')) p++;
        while (p < j->e && isdigit((unsigned char)*p)) p++;
    }
    if (p == start) return -1;
    size_t n = (size_t)(p - start);
    if (n >= 64) return -1;
    char tmp[64];
    memcpy(tmp, start, n);
    tmp[n] = 0;
    if (isdbl) v->n = strtod(tmp, NULL);
    else v->n = (double)strtoll(tmp, NULL, 10);
    j->p = p;
    return 0;
}

static JsonValue *jp_value(Parser *j);

static JsonValue *jp_object(Parser *j) {
    JsonValue *o = vv_new(4);
    if (!o) return NULL;
    j->p++;
    jp_ws(j);
    if (j->p < j->e && *j->p == '}') { j->p++; return o; }
    for (;;) {
        jp_ws(j);
        char *k;
        size_t kn;
        if (jp_string(j, &k, &kn) != 0) { json_free(o); return NULL; }
        jp_ws(j);
        if (j->p >= j->e || *j->p != ':') { free(k); json_free(o); return NULL; }
        j->p++;
        JsonValue *v = jp_value(j);
        if (!v) { free(k); json_free(o); return NULL; }
        JsonMember *nm = (JsonMember *)realloc(o->m, (o->nm + 1) * sizeof(JsonMember));
        if (!nm) { free(k); json_free(v); json_free(o); return NULL; }
        o->m = nm;
        o->m[o->nm].key = k;
        o->m[o->nm].val = v;
        o->nm++;
        jp_ws(j);
        if (j->p >= j->e) { json_free(o); return NULL; }
        if (*j->p == ',') { j->p++; continue; }
        if (*j->p == '}') { j->p++; return o; }
        json_free(o);
        return NULL;
    }
}

static JsonValue *jp_array(Parser *j) {
    JsonValue *v = vv_new(5);
    if (!v) return NULL;
    j->p++;
    jp_ws(j);
    if (j->p < j->e && *j->p == ']') { j->p++; return v; }
    for (;;) {
        JsonValue *e = jp_value(j);
        if (!e) { json_free(v); return NULL; }
        JsonValue **na = (JsonValue **)realloc(v->a, (v->na + 1) * sizeof(JsonValue *));
        if (!na) { json_free(e); json_free(v); return NULL; }
        v->a = na;
        v->a[v->na++] = e;
        jp_ws(j);
        if (j->p >= j->e) { json_free(v); return NULL; }
        if (*j->p == ',') { j->p++; continue; }
        if (*j->p == ']') { j->p++; return v; }
        json_free(v);
        return NULL;
    }
}

static JsonValue *jp_value(Parser *j) {
    jp_ws(j);
    if (j->p >= j->e) return NULL;
    char c = *j->p;
    if (c == '{') return jp_object(j);
    if (c == '[') return jp_array(j);
    if (c == '"') {
        char *s;
        size_t sn;
        if (jp_string(j, &s, &sn) != 0) return NULL;
        JsonValue *v = vv_new(3);
        if (!v) { free(s); return NULL; }
        v->s = s;
        v->slen = sn;
        return v;
    }
    if (c == 't' && (size_t)(j->e - j->p) >= 4 && memcmp(j->p, "true", 4) == 0) {
        j->p += 4;
        JsonValue *v = vv_new(1);
        if (v) v->b = 1;
        return v;
    }
    if (c == 'f' && (size_t)(j->e - j->p) >= 5 && memcmp(j->p, "false", 5) == 0) {
        j->p += 5;
        return vv_new(1);
    }
    if (c == 'n' && (size_t)(j->e - j->p) >= 4 && memcmp(j->p, "null", 4) == 0) {
        j->p += 4;
        return vv_new(0);
    }
    if (c == '-' || c == '+' || isdigit((unsigned char)c)) {
        JsonValue *v = vv_new(2);
        if (!v) return NULL;
        if (jp_number(j, v) != 0) { json_free(v); return NULL; }
        return v;
    }
    return NULL;
}

JsonValue *json_parse(const char *text, size_t len, const char **err) {
    Parser j = { text, text + len };
    jp_ws(&j);
    JsonValue *v = jp_value(&j);
    if (!v) {
        if (err) *err = "parse error";
        return NULL;
    }
    jp_ws(&j);
    if (j.p != j.e) {
        if (err) *err = "trailing data";
        json_free(v);
        return NULL;
    }
    return v;
}

int json_is_obj(const JsonValue *v) { return v && v->type == 4; }
int json_is_arr(const JsonValue *v) { return v && v->type == 5; }

const JsonValue *json_get(const JsonValue *obj, const char *key) {
    if (!json_is_obj(obj)) return NULL;
    for (size_t i = 0; i < obj->nm; i++) {
        if (strcmp(obj->m[i].key, key) == 0) return obj->m[i].val;
    }
    return NULL;
}

int json_as_num(const JsonValue *v, double *out) {
    if (!v || v->type != 2) return -1;
    *out = v->n;
    return 0;
}

int json_as_bool(const JsonValue *v, int *out) {
    if (!v || v->type != 1) return -1;
    *out = v->b;
    return 0;
}

const char *json_as_str(const JsonValue *v) {
    if (!v || v->type != 3) return NULL;
    return v->s;
}

/* ================= builder ================= */

void jsb_init(Jsb *sb) {
    sb->buf = NULL;
    sb->len = 0;
    sb->cap = 0;
}

void jsb_free(Jsb *sb) {
    free(sb->buf);
    sb->buf = NULL;
    sb->len = sb->cap = 0;
}

static void jsb_reserve(Jsb *sb, size_t extra) {
    if (sb->len + extra + 1 <= sb->cap) return;
    size_t nc = sb->cap ? sb->cap : 64;
    while (nc < sb->len + extra + 1) nc *= 2;
    char *nb = (char *)realloc(sb->buf, nc);
    if (nb) {
        sb->buf = nb;
        sb->cap = nc;
    }
}

void jsb_char(Jsb *sb, char c) {
    if (sb->len + 1 >= sb->cap) jsb_reserve(sb, 1);
    sb->buf[sb->len++] = c;
    sb->buf[sb->len] = 0;
}

void jsb_str_n(Jsb *sb, const char *s, size_t n) {
    jsb_reserve(sb, n);
    memcpy(sb->buf + sb->len, s, n);
    sb->len += n;
    sb->buf[sb->len] = 0;
}

void jsb_puts(Jsb *sb, const char *s) {
    jsb_str_n(sb, s, strlen(s));
}

void jsb_printf(Jsb *sb, const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0) return;
    jsb_str_n(sb, tmp, (size_t)n);
}

void jsb_obj_open(Jsb *sb) { jsb_char(sb, '{'); }
void jsb_obj_close(Jsb *sb) { jsb_char(sb, '}'); }
void jsb_arr_open(Jsb *sb) { jsb_char(sb, '['); }
void jsb_arr_close(Jsb *sb) { jsb_char(sb, ']'); }

void jsb_kv_start(Jsb *sb, const char *key) {
    jsb_str(sb, key);
    jsb_char(sb, ':');
}

void jsb_str(Jsb *sb, const char *s) {
    jsb_char(sb, '"');
    for (const char *p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        switch (c) {
        case '"': jsb_str_n(sb, "\\\"", 2); break;
        case '\\': jsb_str_n(sb, "\\\\", 2); break;
        case '\n': jsb_str_n(sb, "\\n", 2); break;
        case '\r': jsb_str_n(sb, "\\r", 2); break;
        case '\t': jsb_str_n(sb, "\\t", 2); break;
        case '\b': jsb_str_n(sb, "\\b", 2); break;
        case '\f': jsb_str_n(sb, "\\f", 2); break;
        default:
            if (c < 0x20) jsb_printf(sb, "\\u%04x", (int)c);
            else jsb_char(sb, (char)c);
        }
    }
    jsb_char(sb, '"');
}

void jsb_int(Jsb *sb, long long v) { jsb_printf(sb, "%lld", v); }
void jsb_double(Jsb *sb, double v) { jsb_printf(sb, "%.17g", v); }