#ifndef CU_WIN_H
#define CU_WIN_H

#include "json.h"

/* window list / focus / foreground. All write into `out` the JSON value. */
int wnd_list_build(Jsb *out);
int wnd_foreground_build(Jsb *out);
int wnd_focus_title(const char *needle, char *err, size_t errsz);

/* clipboard */
int clip_get_text(char **text);          /* returns malloc'd UTF-8, caller frees */
int clip_set_text(const char *text);

/* session self-diagnostics: writes { session_id, desktop, interactive } */
int session_self(Jsb *out);

#endif