/* The night light's client (nuubos-displayd): wlr-gamma-control, as labwc. */
#define _GNU_SOURCE
#include "gamecurve.h"
#include <stdlib.h>
#include <unistd.h>
#include "screen.h"
#include "wlr-gamma-control-unstable-v1.h"

static struct wl_resource *holder;

static void destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }

static void set(struct wl_client *c, struct wl_resource *r, int32_t fd)
{
	size_t size = (size_t)screen_curve_size() * 3 * sizeof(uint16_t), have = 0;
	uint16_t *t = r == holder ? malloc(size) : NULL;
	ssize_t n;
	(void)c;
	while (t && have < size && (n = pread(fd, (char *)t + have, size - have, (off_t)have)) > 0) have += (size_t)n;
	close(fd);
	if (r != holder) return;
	if (!t || have != size) wl_resource_post_error(r, ZWLR_GAMMA_CONTROL_V1_ERROR_INVALID_GAMMA, "wrong size");
	else if (!screen_curve(t)) zwlr_gamma_control_v1_send_failed(r);
	free(t);
}
static const struct zwlr_gamma_control_v1_interface curve_impl = { set, destroy };

static void gone(struct wl_resource *r) { if (r == holder) { holder = NULL; screen_curve(NULL); } }

static void get(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *output)
{
	struct wl_resource *n = wl_resource_create(c, &zwlr_gamma_control_v1_interface, wl_resource_get_version(r), id);
	(void)output;
	if (!n) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(n, &curve_impl, NULL, gone);
	if (holder || !screen_curve_size()) { zwlr_gamma_control_v1_send_failed(n); return; }
	holder = n;
	zwlr_gamma_control_v1_send_gamma_size(n, (uint32_t)screen_curve_size());
}
static const struct zwlr_gamma_control_manager_v1_interface manager_impl = { get, destroy };

static void bind(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	struct wl_resource *r = wl_resource_create(c, &zwlr_gamma_control_manager_v1_interface, (int)v, id);
	(void)d;
	if (r) wl_resource_set_implementation(r, &manager_impl, NULL, NULL); else wl_client_post_no_memory(c);
}

void curve_start(struct wl_display *d) { wl_global_create(d, &zwlr_gamma_control_manager_v1_interface, 1, NULL, bind); }
