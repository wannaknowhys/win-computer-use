#ifndef CU_OPS_H
#define CU_OPS_H

#include "json.h"

typedef int (*OpFn)(const JsonValue *params, Jsb *out);

typedef struct {
    const char *name;
    OpFn fn;
} OpEntry;

const OpEntry *op_find(const char *name);

#endif