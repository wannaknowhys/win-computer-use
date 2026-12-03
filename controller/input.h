#ifndef CU_INPUT_H
#define CU_INPUT_H

void input_set_dry(int dry);           /* 1 = validate only, never inject */
unsigned long input_last_mouse_flags(void); /* dwFlags of last dry-mode mouse INPUT, 0 if none (selftest) */
/* dry-mode keyboard history (selftest): si() stashes the first KEY_HIST_N
   keyboard INPUTs; count + indexed read of wScan/dwFlags/wVk. */
int input_key_event_count(void);
int input_key_event(int idx, unsigned short *scan, unsigned long *flags, unsigned short *vk);
int input_mode_set(const char *mode);  /* "absolute" | "relative" */
int input_mode_is_relative(void);
int input_move_absolute(int x, int y);
int input_move_relative(int dx, int dy);
int input_button(int button, int down);   /* 0=left 1=right 2=middle */
int input_wheel(int delta);
int input_recenter(int x, int y);
int input_key(int vk, int down);
int input_press(const char *name);
int input_key2(const char *name, int down); /* press/release by name, handles shift */
int input_combo(const char *const *names, int count);
int input_type(const char *text);

#endif