#include "rpc.h"
#include "ops.h"

#include <string.h>

static void write_error_obj(Jsb *out, int code, const char *msg) {
    jsb_kv_start(out, "error");
    jsb_obj_open(out);
    jsb_kv_start(out, "code");
    jsb_int(out, code);
    jsb_char(out, ',');
    jsb_kv_start(out, "message");
    jsb_str(out, msg);
    jsb_obj_close(out);
}

static void write_id(Jsb *out, const JsonValue *idv) {
    if (!idv) {
        jsb_puts(out, "null");
        return;
    }
    double d;
    if (json_as_num(idv, &d) == 0) {
        jsb_double(out, d);
        return;
    }
    const char *s = json_as_str(idv);
    if (s) {
        jsb_str(out, s);
        return;
    }
    jsb_puts(out, "null");
}

void rpc_respond_error(Jsb *out, const JsonValue *idv, int code, const char *msg) {
    jsb_obj_open(out);
    jsb_kv_start(out, "jsonrpc");
    jsb_str(out, "2.0");
    jsb_char(out, ',');
    jsb_kv_start(out, "id");
    write_id(out, idv);
    jsb_char(out, ',');
    write_error_obj(out, code, msg);
    jsb_obj_close(out);
}

static void reset_buf(Jsb *sb) {
    sb->len = 0;
    if (sb->buf) sb->buf[0] = 0;
}

int rpc_handle_frame(const char *buf, size_t len, Jsb *out) {
    const char *errmsg = NULL;
    JsonValue *j = json_parse(buf, len, &errmsg);
    if (!j) {
        rpc_respond_error(out, NULL, -32700, errmsg ? errmsg : "parse error");
        return 0;
    }
    const JsonValue *idv = json_get(j, "id");
    const JsonValue *method = json_get(j, "method");
    const char *mname = json_as_str(method);
    if (!mname) {
        rpc_respond_error(out, idv, -32600, "invalid request");
        json_free(j);
        return 0;
    }
    const JsonValue *params = json_get(j, "params");
    const OpEntry *op = op_find(mname);

    jsb_obj_open(out);
    jsb_kv_start(out, "jsonrpc");
    jsb_str(out, "2.0");
    jsb_char(out, ',');
    jsb_kv_start(out, "id");
    write_id(out, idv);
    jsb_char(out, ',');
    if (!op) {
        write_error_obj(out, -32601, "method not found");
    } else {
        jsb_kv_start(out, "result");
        if (op->fn(params, out) != 0) {
            reset_buf(out);
            rpc_respond_error(out, idv, -32000, "handler failed");
        }
    }
    jsb_obj_close(out);
    json_free(j);
    return 0;
}