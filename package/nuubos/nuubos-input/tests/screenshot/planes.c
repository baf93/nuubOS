/* The few of libdrm nuubos-screenshot calls (it is included before this file). */
#undef main
#include <stdarg.h>
#define CK(what, ok) do { if (!(ok)) { printf("FAIL: %s\n", what); return 1; } printf("ok   %s\n", what); } while (0)

static struct buffer { uint32_t w, h, format, pitch; int fd; uint8_t *px; } buffers[8];	/* fb n = buffers[n] */
static struct { uint32_t fb; int64_t v[9]; } planes[3];	/* ids 40, 41, 42: src, dst, zpos */
static int nplanes = 3, side;
static const char *names[] = { "SRC_X", "SRC_Y", "SRC_W", "SRC_H", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H", "zpos" };
static uint32_t W = 64, H = 48;

static struct buffer *make(int n, uint32_t w, uint32_t h, uint32_t format)
{
	struct buffer *b = &buffers[n];
	*b = (struct buffer){ w, h, format, w * (format == DRM_FORMAT_NV12 ? 1 : 4) + 32, memfd_create("fb", 0), NULL };
	size_t size = (size_t)b->pitch * h * 2;
	if (ftruncate(b->fd, (off_t)size)) abort();
	b->px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, b->fd, 0);
	return b;
}
static void fill(struct buffer *b, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t c)
{
	for (uint32_t y = y0; y < y1; y++) for (uint32_t x = x0; x < x1; x++) memcpy(b->px + y * b->pitch + 4 * x, &c, 4);
}
static void place(int n, uint32_t fb, int z, int64_t sx, int64_t sy, int64_t sw, int64_t sh, int64_t x, int64_t y, int64_t w, int64_t h)
{
	int64_t v[9] = { sx << 16, sy << 16, sw << 16, sh << 16, x, y, w, h, z };
	planes[n].fb = fb;
	memcpy(planes[n].v, v, sizeof v);
}

int drmSetClientCap(int fd, uint64_t c, uint64_t v) { (void)fd; (void)c; (void)v; return 0; }
drmModeRes *drmModeGetResources(int fd) { (void)fd; drmModeRes *r = calloc(1, sizeof *r); static uint32_t c[] = { 30 }, k[] = { 20 }; r->count_crtcs = r->count_connectors = 1; r->crtcs = c; r->connectors = k; return r; }
void drmModeFreeResources(drmModeRes *p) { free(p); }
drmModeCrtc *drmModeGetCrtc(int fd, uint32_t id) { (void)fd; drmModeCrtc *c = calloc(1, sizeof *c); c->crtc_id = id; c->mode_valid = 1; c->buffer_id = planes[0].fb; c->mode.hdisplay = (uint16_t)W; c->mode.vdisplay = (uint16_t)H; return c; }
void drmModeFreeCrtc(drmModeCrtc *p) { free(p); }
drmModePlaneRes *drmModeGetPlaneResources(int fd) { (void)fd; drmModePlaneRes *r = calloc(1, sizeof *r); static uint32_t p[] = { 40, 41, 42 }; r->count_planes = (uint32_t)nplanes; r->planes = p; return r; }
void drmModeFreePlaneResources(drmModePlaneRes *p) { free(p); }
static int flips; /* a game that changes picture at each of the next looks */
int drmCloseBufferHandle(int fd, uint32_t h) { (void)fd; (void)h; return 0; }
drmModePlane *drmModeGetPlane(int fd, uint32_t id) { (void)fd; if (flips && id == 41) { flips--; planes[1].fb = planes[1].fb == 1 ? 4 : 1; } drmModePlane *p = calloc(1, sizeof *p); p->plane_id = id; p->fb_id = planes[id - 40].fb; p->crtc_id = p->fb_id ? 30 : 0; return p; }
void drmModeFreePlane(drmModePlane *p) { free(p); }
drmModeObjectProperties *drmModeObjectGetProperties(int fd, uint32_t id, uint32_t type)
{
	static uint32_t ids[9]; static uint64_t values[9];
	(void)fd; (void)type;
	for (uint32_t i = 0; i < 9; i++) { ids[i] = i; values[i] = (uint64_t)planes[id - 40].v[i]; }
	drmModeObjectProperties *o = calloc(1, sizeof *o); o->count_props = 9; o->props = ids; o->prop_values = values; return o;
}
void drmModeFreeObjectProperties(drmModeObjectProperties *p) { free(p); }
drmModePropertyRes *drmModeGetProperty(int fd, uint32_t id)
{
	static struct drm_mode_property_enum e[] = { { 0, "Normal" }, { 1, "Left Side Up" }, { 2, "Upside Down" }, { 3, "Right Side Up" } };
	drmModePropertyRes *p = calloc(1, sizeof *p);
	(void)fd;
	snprintf(p->name, sizeof p->name, "%s", id == 99 ? "panel orientation" : names[id]);
	if (id == 99) { p->count_enums = 4; p->enums = e; }
	return p;
}
void drmModeFreeProperty(drmModePropertyRes *p) { free(p); }
drmModeConnector *drmModeGetConnectorCurrent(int fd, uint32_t id) { (void)fd; (void)id; static uint32_t p[] = { 99 }; static uint64_t v[1]; v[0] = (uint64_t)side; drmModeConnector *c = calloc(1, sizeof *c); c->encoder_id = 10; c->count_props = 1; c->props = p; c->prop_values = v; return c; }
void drmModeFreeConnector(drmModeConnector *p) { free(p); }
drmModeEncoder *drmModeGetEncoder(int fd, uint32_t id) { (void)fd; (void)id; drmModeEncoder *e = calloc(1, sizeof *e); e->crtc_id = 30; return e; }
void drmModeFreeEncoder(drmModeEncoder *p) { free(p); }
drmModeFB2 *drmModeGetFB2(int fd, uint32_t id)
{
	(void)fd;
	struct buffer *b = &buffers[id];
	drmModeFB2 *f = calloc(1, sizeof *f);
	f->width = b->w; f->height = b->h; f->pixel_format = b->format; f->handles[0] = id; f->pitches[0] = b->pitch;
	if (b->format == DRM_FORMAT_NV12) { f->handles[1] = id; f->pitches[1] = b->pitch; f->offsets[1] = b->pitch * b->h; }
	return f;
}
void drmModeFreeFB2(drmModeFB2 *p) { free(p); }
int drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *out) { (void)fd; (void)flags; *out = dup(buffers[handle].fd); return *out < 0; }

static uint32_t at(const struct picture *p, uint32_t x, uint32_t y)
{
	const uint8_t *c = p->rows + y * (1 + (size_t)p->width * 3) + 1 + 3 * x;
	return (uint32_t)(c[0] << 16 | c[1] << 8 | c[2]);
}
static bool near(uint32_t a, uint32_t b) { for (int i = 0; i < 24; i += 8) if (abs((int)(a >> i & 255) - (int)(b >> i & 255)) > 2) return false; return true; }

int main(void)
{
	struct picture p = { 0 };
	drmModeCrtc *c = drmModeGetCrtc(0, 30);
	drmModeRes *r = drmModeGetResources(0);
	struct buffer *home = make(1, 64, 48, DRM_FORMAT_XRGB8888), *menu = make(2, 64, 48, DRM_FORMAT_ARGB8888), *video = make(3, 32, 16, DRM_FORMAT_NV12);

	fill(home, 0, 0, 64, 48, 0x112233);
	fill(home, 0, 0, 1, 1, 0xff0000);
	fill(menu, 0, 0, 20, 48, 0xff445566);
	fill(menu, 20, 0, 40, 48, 0x80000000);
	place(1, 1, 1, 0, 0, 64, 48, 0, 0, 64, 48);
	place(2, 2, 2, 0, 0, 64, 48, 0, 0, 64, 48);
	CK("Home and the menu", !draw_crtc(0, c, &p) && p.width == 64 && p.height == 48);
	CK("the menu covers", at(&p, 5, 5) == 0x445566 && at(&p, 0, 0) == 0x445566);
	CK("the menu's shade", near(at(&p, 30, 20), 0x081119));
	CK("Home beside it", at(&p, 50, 47) == 0x112233);
	free(p.rows);

	planes[1].fb = 0;
	memset(video->px, 235, (size_t)video->pitch * 16);
	memset(video->px + video->pitch * 16, 128, (size_t)video->pitch * 8);
	for (int y = 0; y < 16; y++) memset(video->px + (uint32_t)y * video->pitch, 16, 16);
	place(0, 3, 0, 0, 0, 32, 16, 0, 8, 64, 32);
	CK("a video, scaled, under the menu", !draw_crtc(0, c, &p) && at(&p, 63, 30) == 0xffffff && at(&p, 45, 20) == 0xffffff && at(&p, 5, 20) == 0x445566 && near(at(&p, 35, 20), 0x7f7f7f));
	CK("black where nothing is", at(&p, 60, 2) == 0 && at(&p, 60, 45) == 0);
	free(p.rows);

	planes[0].fb = 0; planes[2].fb = 0;
	place(1, 1, 1, 0, 0, 64, 48, -4, -4, 64, 48);
	CK("partly off the screen", !draw_crtc(0, c, &p) && at(&p, 59, 43) == 0x112233 && at(&p, 60, 10) == 0);
	free(p.rows);

	/* The game changes picture during the copy: the one on the screen then. */
	struct buffer *next = make(4, 64, 48, DRM_FORMAT_XRGB8888);
	fill(next, 0, 0, 64, 48, 0x778899);
	place(1, 1, 1, 0, 0, 64, 48, 0, 0, 64, 48);
	flips = 4;
	CK("a picture that changes meanwhile is copied again", !draw_crtc(0, c, &p) && flips == 0 && at(&p, 9, 9) == (planes[1].fb == 4 ? 0x778899 : 0x112233));
	free(p.rows);

	/* As screen.h: upright (x, y) is at (y, W - 1 - x) of the panel. */
	place(1, 1, 1, 0, 0, 64, 48, 0, 0, 64, 48);
	for (side = 1; side < 4; side++) {
		CK("turned", !draw_crtc(0, c, &p));
		upright(0, r, 30, &p);
		CK("a panel on its side: upright", side == 2 ? p.width == 64 && at(&p, 63, 47) == 0xff0000 : p.width == 48 && p.height == 64 && at(&p, side == 1 ? 47 : 0, side == 1 ? 0 : 63) == 0xff0000);
		free(p.rows);
	}
	side = 0; nplanes = 0; c->buffer_id = 1;
	CK("no plane listed: the CRTC's own picture", !draw_crtc(0, c, &p) && at(&p, 0, 0) == 0xff0000);
	free(p.rows); drmModeFreeCrtc(c); drmModeFreeResources(r);
	return 0;
}
