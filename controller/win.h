#ifndef CU_WIN_H
#define CU_WIN_H

#include "json.h"

/* window list / focus / foreground. All write into `out` the JSON value. */
int wnd_list_build(Jsb *out);
int wnd_foreground_build(Jsb *out);
int wnd_focus_title(const char *needle, char *err, size_t errsz);

/* Full record for one window; -1 + err when the hwnd is not a window. */
int wnd_info(HWND h, Jsb *out, char *err, size_t errsz);

/* Find filter: every non-NULL field must match. Title is a case-insensitive
   substring; class is an exact (case-insensitive) class name; pid is exact;
   visible matches IsWindowVisible when has_visible is set. */
typedef struct {
    const char *title;
    const char *cls;
    int has_pid;
    unsigned long pid;
    int has_visible;
    int visible;
} WndFindFilter;
int wnd_find_build(Jsb *out, const WndFindFilter *f);

/* hwnd-addressed ops. All validate IsWindow first (-1 + err otherwise).
   wnd_move: w/h <= 0 keeps the current size; out_rect gets the rect after
   the move. wnd_show_state cmd is SW_MINIMIZE / SW_MAXIMIZE / SW_RESTORE. */
int wnd_focus_hwnd(HWND h, char *err, size_t errsz);
int wnd_move(HWND h, int x, int y, int w, int hh, char *err, size_t errsz, RECT *out_rect);
int wnd_show_state(HWND h, int cmd, char *err, size_t errsz);
int wnd_close(HWND h, char *err, size_t errsz);

/* clipboard */
int clip_get_text(char **text);          /* returns malloc'd UTF-8, caller frees */
int clip_set_text(const char *text);

/* session self-diagnostics: writes { session_id, desktop, interactive } */
int session_self(Jsb *out);

#endif