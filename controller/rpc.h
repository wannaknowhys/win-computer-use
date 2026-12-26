#ifndef CU_RPC_H
#define CU_RPC_H

#include "json.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Build a JSON-RPC response for one request frame into `out`.
   Returns 0 on success. Caller owns `out.buf`. */
int rpc_handle_frame(const char *buf, size_t len, Jsb *out);

void rpc_respond_error(Jsb *out, const JsonValue *idv, int code, const char *msg);

/* Message for the next handler-failure (-32000) response. A handler that
   returns -1 should stash a specific message here first; unset means the
   generic "handler failed". Cleared at the start of every frame. */
void rpc_set_last_error(const char *msg);

#ifdef __cplusplus
}
#endif

#endif