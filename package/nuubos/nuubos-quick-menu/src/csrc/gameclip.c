/* The clipboard of the programs on the display (wl_data_device_manager): the
 * terminal does not start without one. The text goes from the program that
 * copied it to the one that asks, never through here. No drag and drop: a
 * drag is called off at once. */
#define _GNU_SOURCE
#include "gameclip.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct source { char **types; size_t count; };

static struct wl_list devices;
static struct wl_resource *selection; /* wl_data_source */
/* Of `selection`: an offer made for another one gives nothing. */
static uintptr_t turn;

static void destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }

/* ---- what is offered to a program ---- */

static void accept_type(struct wl_client *c, struct wl_resource *r, uint32_t serial, const char *type) { (void)c; (void)r; (void)serial; (void)type; }
static void receive(struct wl_client *c, struct wl_resource *r, const char *type, int32_t fd)
{
	(void)c;
	if (selection && (uintptr_t)wl_resource_get_user_data(r) == turn) wl_data_source_send_send(selection, type, fd);
	close(fd);
}
static void finish(struct wl_client *c, struct wl_resource *r) { (void)c; (void)r; }
static void offer_actions(struct wl_client *c, struct wl_resource *r, uint32_t all, uint32_t one) { (void)c; (void)r; (void)all; (void)one; }
static const struct wl_data_offer_interface offer_impl = { accept_type, receive, destroy, finish, offer_actions };

static void tell(struct wl_resource *device)
{
	struct source *s = selection ? wl_resource_get_user_data(selection) : NULL;
	struct wl_resource *offer;
	if (!s) { wl_data_device_send_selection(device, NULL); return; }
	offer = wl_resource_create(wl_resource_get_client(device), &wl_data_offer_interface, wl_resource_get_version(device), 0);
	if (!offer) { wl_resource_post_no_memory(device); return; }
	wl_resource_set_implementation(offer, &offer_impl, (void *)turn, NULL);
	wl_data_device_send_data_offer(device, offer);
	for (size_t i = 0; i < s->count; i++) wl_data_offer_send_offer(offer, s->types[i]);
	wl_data_device_send_selection(device, offer);
}

static void choose(struct wl_resource *source)
{
	struct wl_resource *r;
	if (source == selection) return;
	if (selection) wl_data_source_send_cancelled(selection);
	selection = source;
	turn++;
	wl_resource_for_each(r, &devices) tell(r);
}

/* ---- what a program copied ---- */

static void add_type(struct wl_client *c, struct wl_resource *r, const char *type)
{
	struct source *s = wl_resource_get_user_data(r);
	char **more = realloc(s->types, (s->count + 1) * sizeof *more);
	(void)c;
	if (more) s->types = more;
	if (!more || !(more[s->count] = strdup(type))) { wl_resource_post_no_memory(r); return; }
	s->count++;
}
static void source_actions(struct wl_client *c, struct wl_resource *r, uint32_t all) { (void)c; (void)r; (void)all; }
static const struct wl_data_source_interface source_impl = { add_type, destroy, source_actions };

static void source_gone(struct wl_resource *r)
{
	struct source *s = wl_resource_get_user_data(r);
	struct wl_resource *d;
	if (r == selection) {
		selection = NULL;
		turn++;
		wl_resource_for_each(d, &devices) tell(d);
	}
	while (s->count) free(s->types[--s->count]);
	free(s->types);
	free(s);
}

static void create_source(struct wl_client *c, struct wl_resource *m, uint32_t id)
{
	struct wl_resource *r = wl_resource_create(c, &wl_data_source_interface, wl_resource_get_version(m), id);
	struct source *s = calloc(1, sizeof *s);
	if (!r || !s) { if (r) wl_resource_destroy(r); free(s); wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(r, &source_impl, s, source_gone);
}

/* ---- a program's side of the seat ---- */

static void drag(struct wl_client *c, struct wl_resource *r, struct wl_resource *source, struct wl_resource *from, struct wl_resource *icon, uint32_t serial)
{
	(void)c; (void)r; (void)from; (void)icon; (void)serial;
	if (source) wl_data_source_send_cancelled(source);
}
static void set_selection(struct wl_client *c, struct wl_resource *r, struct wl_resource *source, uint32_t serial) { (void)c; (void)r; (void)serial; choose(source); }
static const struct wl_data_device_interface device_impl = { drag, set_selection, destroy };

static void device_gone(struct wl_resource *r) { wl_list_remove(wl_resource_get_link(r)); }

static void get_device(struct wl_client *c, struct wl_resource *m, uint32_t id, struct wl_resource *seat)
{
	struct wl_resource *r = wl_resource_create(c, &wl_data_device_interface, wl_resource_get_version(m), id);
	(void)seat;
	if (!r) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(r, &device_impl, NULL, device_gone);
	wl_list_insert(&devices, wl_resource_get_link(r));
	if (selection) tell(r);
}
static const struct wl_data_device_manager_interface manager_impl = { .create_data_source = create_source, .get_data_device = get_device };

static void bind(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	struct wl_resource *r = wl_resource_create(c, &wl_data_device_manager_interface, (int)v, id);
	(void)d;
	if (r) wl_resource_set_implementation(r, &manager_impl, NULL, NULL); else wl_client_post_no_memory(c);
}

void clip_start(struct wl_display *d)
{
	wl_list_init(&devices);
	wl_global_create(d, &wl_data_device_manager_interface, 3, NULL, bind);
}
