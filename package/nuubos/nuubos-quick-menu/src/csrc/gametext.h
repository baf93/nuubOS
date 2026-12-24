/* Text for the game's client from the on-screen keyboard: text-input-v3 for
 * the client, input-method-v2 for the Quick Menu (ime.rs), as labwc does. */
#ifndef NUUBOS_GAMETEXT_H
#define NUUBOS_GAMETEXT_H
#include <wayland-server.h>

void text_start(struct wl_display *display);
void text_focus(struct wl_resource *surface);
#endif
