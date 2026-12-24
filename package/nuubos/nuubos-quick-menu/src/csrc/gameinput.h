/* Keyboard and mouse of the game's client (gamewl.c): the evdev devices, read
 * by the compositor's own thread and only while a client has a seat. */
#ifndef NUUBOS_GAMEINPUT_H
#define NUUBOS_GAMEINPUT_H
#include <wayland-server.h>

void input_start(struct wl_display *display, int width, int height);
void input_size(int width, int height);
/* The surface that gets the keys and the pointer; NULL: none. */
void input_focus(struct wl_resource *surface);
#endif
