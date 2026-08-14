#ifndef CU_RPC_H
#define CU_RPC_H

#include "json.h"

/* Build a JSON-RPC response for one request frame into `out`.
   Returns 0 on success. Caller owns `out.buf`. */
int rpc_handle_frame(const char *buf, size_t len, Jsb *out);

void rpc_respond_error(Jsb *out, const JsonValue *idv, int code, const char *msg);

#endif