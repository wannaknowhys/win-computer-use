#ifndef CU_JSON_H
#define CU_JSON_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct JsonValue JsonValue;

typedef struct {
    char *key;
    JsonValue *val;
} JsonMember;

struct JsonValue {
    int type;      /* 0 null 1 bool 2 num 3 str 4 obj 5 arr */
    int b;
    double n;
    char *s;
    size_t slen;
    JsonMember *m;
    size_t nm;
    JsonValue **a;
    size_t na;
};

/* --- parse --- */
JsonValue *json_parse(const char *text, size_t len, const char **err);
void json_free(JsonValue *v);

/* --- typed accessors --- */
int json_is_obj(const JsonValue *v);
int json_is_arr(const JsonValue *v);
const JsonValue *json_get(const JsonValue *obj, const char *key);
int json_as_num(const JsonValue *v, double *out);
int json_as_bool(const JsonValue *v, int *out);
const char *json_as_str(const JsonValue *v);

/* --- string builder (output) --- */
typedef struct {
    char *buf;
    size_t len;
    size_t cap;
} Jsb;

void jsb_init(Jsb *sb);
void jsb_free(Jsb *sb);
void jsb_puts(Jsb *sb, const char *s);
void jsb_printf(Jsb *sb, const char *fmt, ...);
void jsb_char(Jsb *sb, char c);

void jsb_obj_open(Jsb *sb);
void jsb_obj_close(Jsb *sb);
void jsb_arr_open(Jsb *sb);
void jsb_arr_close(Jsb *sb);
void jsb_kv_start(Jsb *sb, const char *key); /* writes "key": then caller writes value */
void jsb_str(Jsb *sb, const char *s);
void jsb_str_n(Jsb *sb, const char *s, size_t n);
void jsb_int(Jsb *sb, long long v);
void jsb_double(Jsb *sb, double v);

#ifdef __cplusplus
}
#endif

#endif