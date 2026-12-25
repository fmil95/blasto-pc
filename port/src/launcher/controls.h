#ifndef CONTROLS_H
#define CONTROLS_H

/* The window where the controls are set, for the keyboard and mouse or
 * for the controller (DEV_KEYS, DEV_JOY in binds.h). Its OK writes them to
 * blasto.ini. Returns when it is closed. */
void controls_window(HWND owner, int device, const char *ini_path, HFONT font, int dpi);

#endif
