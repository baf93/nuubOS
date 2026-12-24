#define _GNU_SOURCE
#include "gametext.h"
#include <stdlib.h>
#include <string.h>
#include "input-method-unstable-v2.h"
#include "text-input-unstable-v3.h"

struct field { /* a client's text input */
	struct wl_list link;
	struct wl_resource *res;
	uint32_t commits;
	bool on, want_on, reset;	/* reset: enabled again since the last commit */
	char *around;
	int32_t cursor, anchor;
	uint32_t hint, purpose;
	bool has_around;
};

static struct wl_list fields;
static struct wl_resource *focus, *method;	/* one input method: the Quick Menu */
static struct wl_listener focus_gone;
static struct field *active;
static uint32_t dones;	/* sent to the method; its commits name the last one */
static struct { char *text; uint32_t before, after; bool erase; } typed;

static void destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }

/* ---- to the method ---- */

static void describe(struct field *f)
{
	if (f->has_around) zwp_input_method_v2_send_surrounding_text(method, f->around, (uint32_t)f->cursor, (uint32_t)f->anchor);
	zwp_input_method_v2_send_content_type(method, f->hint, f->purpose);
	zwp_input_method_v2_send_done(method);
	dones++;
}

static void set_active(struct field *f, bool again)
{
	if (active == f && !again) return;
	if (method && active) zwp_input_method_v2_send_deactivate(method);
	active = f;
	if (!method) return;
	if (f) { zwp_input_method_v2_send_activate(method); describe(f); }
	else { zwp_input_method_v2_send_done(method); dones++; }
}

/* ---- text-input-v3 ---- */

static struct field *of(struct wl_resource *r) { return wl_resource_get_user_data(r); }

static void enable(struct wl_client *c, struct wl_resource *r)
{
	struct field *f = of(r);
	(void)c;
	f->want_on = f->reset = true;
	f->has_around = false;
	f->hint = f->purpose = 0;
}
static void disable(struct wl_client *c, struct wl_resource *r) { (void)c; of(r)->want_on = false; }

static void set_around(struct wl_client *c, struct wl_resource *r, const char *text, int32_t cursor, int32_t anchor)
{
	struct field *f = of(r);
	int32_t len = (int32_t)strlen(text);
	(void)c;
	if (cursor < 0 || cursor > len || anchor < 0 || anchor > len) return;
	free(f->around);
	f->around = strdup(text);
	f->has_around = f->around != NULL;
	f->cursor = cursor;
	f->anchor = anchor;
}
static void set_cause(struct wl_client *c, struct wl_resource *r, uint32_t cause) { (void)c; (void)r; (void)cause; }
static void set_type(struct wl_client *c, struct wl_resource *r, uint32_t hint, uint32_t purpose) { (void)c; of(r)->hint = hint; of(r)->purpose = purpose; }
static void set_rect(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) { (void)c; (void)r; (void)x; (void)y; (void)w; (void)h; }

static bool focused(struct wl_resource *r) { return focus && wl_resource_get_client(r) == wl_resource_get_client(focus); }

static void commit_field(struct wl_client *c, struct wl_resource *r)
{
	struct field *f = of(r);
	(void)c;
	f->commits++;
	f->on = f->want_on;
	if (f->on && focused(r)) {
		if (active == f && !f->reset) { if (method) describe(f); }
		else set_active(f, true);
	} else if (active == f) set_active(NULL, false);
	f->reset = false;
}

static const struct zwp_text_input_v3_interface field_impl = {
	.destroy = destroy, .enable = enable, .disable = disable, .set_surrounding_text = set_around,
	.set_text_change_cause = set_cause, .set_content_type = set_type, .set_cursor_rectangle = set_rect, .commit = commit_field,
};

static void field_gone(struct wl_resource *r)
{
	struct field *f = of(r);
	if (active == f) set_active(NULL, false);
	wl_list_remove(&f->link);
	free(f->around);
	free(f);
}

static void get_field(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *seat)
{
	struct field *f = calloc(1, sizeof *f);
	(void)seat;
	if (!f || !(f->res = wl_resource_create(c, &zwp_text_input_v3_interface, wl_resource_get_version(r), id))) {
		free(f);
		wl_client_post_no_memory(c);
		return;
	}
	wl_list_insert(&fields, &f->link);
	wl_resource_set_implementation(f->res, &field_impl, f, field_gone);
	if (focused(f->res)) zwp_text_input_v3_send_enter(f->res, focus);
}
static const struct zwp_text_input_manager_v3_interface fields_impl = { destroy, get_field };

/* ---- input-method-v2 ---- */

static void type_text(struct wl_client *c, struct wl_resource *r, const char *text) { (void)c; (void)r; free(typed.text); typed.text = strdup(text); }
static void type_preview(struct wl_client *c, struct wl_resource *r, const char *text, int32_t a, int32_t b) { (void)c; (void)r; (void)text; (void)a; (void)b; }
static void type_erase(struct wl_client *c, struct wl_resource *r, uint32_t before, uint32_t after) { (void)c; (void)r; typed.erase = true; typed.before = before; typed.after = after; }

static void type_commit(struct wl_client *c, struct wl_resource *r, uint32_t serial)
{
	(void)c;
	if (r == method && active && serial == dones) {
		if (typed.erase) zwp_text_input_v3_send_delete_surrounding_text(active->res, typed.before, typed.after);
		if (typed.text) zwp_text_input_v3_send_commit_string(active->res, typed.text);
		zwp_text_input_v3_send_done(active->res, active->commits);
	}
	free(typed.text);
	memset(&typed, 0, sizeof typed);
}

static const struct zwp_input_popup_surface_v2_interface popup_impl = { destroy };
static const struct zwp_input_method_keyboard_grab_v2_interface grab_impl = { destroy };
static void get_popup(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface)
{
	struct wl_resource *n = wl_resource_create(c, &zwp_input_popup_surface_v2_interface, wl_resource_get_version(r), id);
	(void)surface;
	if (n) wl_resource_set_implementation(n, &popup_impl, NULL, NULL); else wl_client_post_no_memory(c);
}
static void get_grab(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
	struct wl_resource *n = wl_resource_create(c, &zwp_input_method_keyboard_grab_v2_interface, wl_resource_get_version(r), id);
	if (n) wl_resource_set_implementation(n, &grab_impl, NULL, NULL); else wl_client_post_no_memory(c);
}
static const struct zwp_input_method_v2_interface method_impl = {
	.commit_string = type_text, .set_preedit_string = type_preview, .delete_surrounding_text = type_erase,
	.commit = type_commit, .get_input_popup_surface = get_popup, .grab_keyboard = get_grab, .destroy = destroy,
};
static void method_gone(struct wl_resource *r) { if (r == method) method = NULL; }

static void get_method(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t id)
{
	struct wl_resource *n = wl_resource_create(c, &zwp_input_method_v2_interface, wl_resource_get_version(r), id);
	(void)seat;
	if (!n) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(n, &method_impl, NULL, method_gone);
	if (method) { zwp_input_method_v2_send_unavailable(n); return; }
	method = n;
	dones = 0;
	if (active) { zwp_input_method_v2_send_activate(method); describe(active); }
}
static const struct zwp_input_method_manager_v2_interface methods_impl = { get_method, destroy };

/* ---- focus ---- */

static void on_focus_gone(struct wl_listener *l, void *data)
{
	(void)data;
	wl_list_remove(&l->link);
	wl_list_init(&l->link);
	focus = NULL;
	set_active(NULL, false);
}

void text_focus(struct wl_resource *surface)
{
	struct field *f;
	if (surface == focus) return;
	set_active(NULL, false);
	if (focus) wl_list_for_each(f, &fields, link) if (focused(f->res)) zwp_text_input_v3_send_leave(f->res, focus);
	wl_list_remove(&focus_gone.link);
	wl_list_init(&focus_gone.link);
	focus = surface;
	if (!focus) return;
	wl_resource_add_destroy_listener(focus, &focus_gone);
	wl_list_for_each(f, &fields, link) if (focused(f->res)) zwp_text_input_v3_send_enter(f->res, focus);
}

static void bind(struct wl_client *c, void *d, uint32_t v, uint32_t id)
{
	struct wl_resource *r = wl_resource_create(c, d ? &zwp_input_method_manager_v2_interface : &zwp_text_input_manager_v3_interface, (int)v, id);
	if (!r) { wl_client_post_no_memory(c); return; }
	wl_resource_set_implementation(r, d ? (const void *)&methods_impl : (const void *)&fields_impl, NULL, NULL);
}

void text_start(struct wl_display *d)
{
	wl_list_init(&fields);
	focus_gone.notify = on_focus_gone;
	wl_list_init(&focus_gone.link);
	wl_global_create(d, &zwp_text_input_manager_v3_interface, 1, NULL, bind);
	wl_global_create(d, &zwp_input_method_manager_v2_interface, 1, (void *)1, bind);
}
