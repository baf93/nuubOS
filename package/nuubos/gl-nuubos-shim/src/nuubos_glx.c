/* SPDX-License-Identifier: GPL-3.0-or-later */
/* -------------------------------------------------------------------------- */
/* GLX on EGL for X11-only ports (docs/dev/gl-shim.md "GLX")                  */
/*                                                                            */
/* Included at the end of nuubos_gl_shim.c (one translation unit: it uses the */
/* shim's context registry and real_* pointers). nuubOS has no GLX: Mesa is   */
/* built without X11 and Xwayland draws in software. A few PortMaster ports   */
/* (Search and Rescue II, SFML games such as The Secret Chronicles and Open   */
/* Hexagon) only know GLX. Here a GLX context is a GLES context of the system */
/* Mesa (through the shim's desktop-GL layer), a GLX drawable an EGL pbuffer  */
/* of the window's size on the surfaceless platform, and glXSwapBuffers      */
/* copies the pbuffer into the X window (XPutImage). No X headers in the     */
/* image: the few Xlib calls are resolved at run time from the port's own    */
/* libX11, with the structures declared here as Xlib lays them out.          */
/* -------------------------------------------------------------------------- */

typedef struct _XDisplay Display;
typedef unsigned long XID;
typedef XID GLXDrawable, GLXWindow, GLXPbuffer, GLXPixmap, Pixmap, Window, Font;
typedef unsigned long VisualID;
typedef struct Visual Visual;
typedef struct {
    Visual *visual;
    VisualID visualid;
    int screen;
    int depth;
    int c_class;
    unsigned long red_mask, green_mask, blue_mask;
    int colormap_size;
    int bits_per_rgb;
} XVisualInfo;
typedef struct XImage XImage;
typedef void *GC;

/* GLX tokens (glx.h / glxext.h). */
#define GLX_USE_GL 1
#define GLX_BUFFER_SIZE 2
#define GLX_LEVEL 3
#define GLX_RGBA 4
#define GLX_DOUBLEBUFFER 5
#define GLX_STEREO 6
#define GLX_AUX_BUFFERS 7
#define GLX_RED_SIZE 8
#define GLX_GREEN_SIZE 9
#define GLX_BLUE_SIZE 10
#define GLX_ALPHA_SIZE 11
#define GLX_DEPTH_SIZE 12
#define GLX_STENCIL_SIZE 13
#define GLX_ACCUM_RED_SIZE 14
#define GLX_ACCUM_GREEN_SIZE 15
#define GLX_ACCUM_BLUE_SIZE 16
#define GLX_ACCUM_ALPHA_SIZE 17
#define GLX_CONFIG_CAVEAT 0x20
#define GLX_X_VISUAL_TYPE 0x22
#define GLX_TRANSPARENT_TYPE 0x23
#define GLX_NONE 0x8000
#define GLX_TRUE_COLOR 0x8002
#define GLX_VISUAL_ID 0x800B
#define GLX_DRAWABLE_TYPE 0x8010
#define GLX_RENDER_TYPE 0x8011
#define GLX_X_RENDERABLE 0x8012
#define GLX_FBCONFIG_ID 0x8013
#define GLX_RGBA_TYPE 0x8014
#define GLX_MAX_PBUFFER_WIDTH 0x8016
#define GLX_MAX_PBUFFER_HEIGHT 0x8017
#define GLX_MAX_PBUFFER_PIXELS 0x8018
#define GLX_PRESERVED_CONTENTS 0x801B
#define GLX_LARGEST_PBUFFER 0x801C
#define GLX_WIDTH 0x801D
#define GLX_HEIGHT 0x801E
#define GLX_PBUFFER_HEIGHT 0x8040
#define GLX_PBUFFER_WIDTH 0x8041
#define GLX_WINDOW_BIT 0x1
#define GLX_PIXMAP_BIT 0x2
#define GLX_PBUFFER_BIT 0x4
#define GLX_RGBA_BIT 0x1
#define GLX_SAMPLE_BUFFERS 100000
#define GLX_SAMPLES 100001
#define GLX_FRAMEBUFFER_SRGB_CAPABLE_ARB 0x20B2
#define GLX_VENDOR 1
#define GLX_VERSION 2
#define GLX_EXTENSIONS 3
#define GLX_BAD_ATTRIBUTE 2

#define GLX_EXT_STRING "GLX_ARB_create_context GLX_ARB_create_context_profile " \
    "GLX_ARB_get_proc_address GLX_EXT_swap_control GLX_MESA_swap_control " \
    "GLX_SGI_swap_control GLX_SGIX_fbconfig GLX_SGIX_pbuffer"

/* EGL values the shim's own minimal EGL declarations lack (egl.h). */
typedef intptr_t EGLAttrib;
#ifndef EGL_ALPHA_SIZE
#define EGL_ALPHA_SIZE 0x3021
#define EGL_BLUE_SIZE 0x3022
#define EGL_GREEN_SIZE 0x3023
#define EGL_RED_SIZE 0x3024
#define EGL_DEPTH_SIZE 0x3025
#define EGL_STENCIL_SIZE 0x3026
#endif
#ifndef EGL_SURFACE_TYPE
#define EGL_SURFACE_TYPE 0x3033
#endif
#ifndef EGL_PBUFFER_BIT
#define EGL_PBUFFER_BIT 0x0001
#endif
#ifndef EGL_HEIGHT
#define EGL_HEIGHT 0x3056
#define EGL_WIDTH 0x3057
#endif
#ifndef EGL_DEFAULT_DISPLAY
#define EGL_DEFAULT_DISPLAY ((void *)0)
#endif
#ifndef EGL_OPENGL_ES_API
#define EGL_OPENGL_ES_API 0x30A0
#endif
#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif

struct GlxConfig { int id; };
static struct GlxConfig glx_config = { 1 };
typedef struct GlxConfig *GLXFBConfig;

struct GlxContext {
    EGLContext egl;
    int destroyed;
};
typedef struct GlxContext *GLXContext;

/* A window or pbuffer GLX draws to, and its EGL pbuffer. */
struct GlxSurface {
    XID xid;
    int is_pbuffer;
    EGLSurface egl;
    int w, h;
    uint32_t *pixels;   /* glReadPixels target */
    char *image_data;   /* XImage pixels (BGRX, top-down) */
    XImage *image;
    GC gc;
    struct GlxSurface *next;
};

static struct {
    pthread_mutex_t lock;
    int ready, failed;
    void *egl_lib;
    EGLDisplay dpy;
    EGLConfig cfg;
    struct GlxSurface *surfaces;
    XID next_pbuffer;
    int interval;
    struct timespec last_swap;
    EGLBoolean (*Initialize)(EGLDisplay, EGLint *, EGLint *);
    EGLDisplay (*GetPlatformDisplay)(EGLenum, void *, const EGLAttrib *);
    EGLBoolean (*ChooseConfig)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *);
    EGLSurface (*CreatePbufferSurface)(EGLDisplay, EGLConfig, const EGLint *);
    EGLBoolean (*DestroySurface)(EGLDisplay, EGLSurface);
    EGLBoolean (*BindAPI)(EGLenum);
    void (*ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
    void (*GetIntegerv)(GLenum, GLint *);
    void (*BindFramebuffer)(GLenum, GLuint);
    void (*BindBuffer)(GLenum, GLuint);
    void (*PixelStorei)(GLenum, GLint);
    void (*Finish)(void);
    /* Xlib, from the port's own libX11. */
    int (*XGetGeometry)(Display *, XID, Window *, int *, int *, unsigned *, unsigned *,
                        unsigned *, unsigned *);
    XVisualInfo *(*XGetVisualInfo)(Display *, long, XVisualInfo *, int *);
    XImage *(*XCreateImage)(Display *, Visual *, unsigned, int, int, char *, unsigned,
                            unsigned, int, int);
    int (*XPutImage)(Display *, XID, GC, XImage *, int, int, int, int, unsigned, unsigned);
    GC (*XCreateGC)(Display *, XID, unsigned long, void *);
    int (*XFreeGC)(Display *, GC);
    int (*XFree)(void *);
    int (*XFlush)(Display *);
    int (*XDefaultScreen)(Display *);
} glx = { .lock = PTHREAD_MUTEX_INITIALIZER, .next_pbuffer = 0x7e000000, .interval = 1 };

static void *glx_lookup(const char *name);
SHIM_EXPORT(void *, glXGetProcAddress, (const GLubyte *name));
SHIM_EXPORT(void *, glXGetProcAddressARB, (const GLubyte *name));
static __thread GLXContext glx_current;
static __thread GLXDrawable glx_current_draw, glx_current_read;
static __thread Display *glx_current_dpy;

static void *glx_sym(void *h, const char *name)
{
    return ((void *(*)(void *, const char *))real_dlsym_fn)(h, name);
}

/* Once per process: the surfaceless EGL display and its one config. */
static int glx_init(void)
{
    pthread_mutex_lock(&glx.lock);
    if (glx.ready || glx.failed) {
        int ok = glx.ready;
        pthread_mutex_unlock(&glx.lock);
        return ok;
    }
    shim_ensure_init();
    const char *path = mesa_path("libEGL.so.1");
    glx.egl_lib = ((void *(*)(const char *, int))real_dlopen_fn)(
        path, shim_dl_flags(path, RTLD_NOW | RTLD_GLOBAL));
    void *h = glx.egl_lib;
    if (h) {
        glx.Initialize = glx_sym(h, "eglInitialize");
        glx.GetPlatformDisplay = glx_sym(h, "eglGetPlatformDisplay");
        glx.ChooseConfig = glx_sym(h, "eglChooseConfig");
        glx.CreatePbufferSurface = glx_sym(h, "eglCreatePbufferSurface");
        glx.DestroySurface = glx_sym(h, "eglDestroySurface");
        glx.BindAPI = glx_sym(h, "eglBindAPI");
        /* The shim's own EGL wrappers find the real functions here. */
        if (!real_egl_getproc) real_egl_getproc = glx_sym(h, "eglGetProcAddress");
        if (!real_egl_create_context) real_egl_create_context = glx_sym(h, "eglCreateContext");
        if (!real_egl_make_current) real_egl_make_current = glx_sym(h, "eglMakeCurrent");
        if (!real_egl_destroy_context) real_egl_destroy_context = glx_sym(h, "eglDestroyContext");
    }
    /* The port's libX11, also when it was loaded with RTLD_LOCAL. */
    void *x = ((void *(*)(const char *, int))real_dlopen_fn)("libX11.so.6", RTLD_LAZY | RTLD_NOLOAD);
    if (!x)
        x = RTLD_DEFAULT;
    glx.XGetGeometry = glx_sym(x, "XGetGeometry");
    glx.XGetVisualInfo = glx_sym(x, "XGetVisualInfo");
    glx.XCreateImage = glx_sym(x, "XCreateImage");
    glx.XPutImage = glx_sym(x, "XPutImage");
    glx.XCreateGC = glx_sym(x, "XCreateGC");
    glx.XFreeGC = glx_sym(x, "XFreeGC");
    glx.XFree = glx_sym(x, "XFree");
    glx.XFlush = glx_sym(x, "XFlush");
    glx.XDefaultScreen = glx_sym(x, "XDefaultScreen");

    EGLint n = 0;
    static const EGLint attrs[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE
    };
    if (!h || !glx.Initialize || !glx.GetPlatformDisplay || !glx.ChooseConfig ||
        !glx.CreatePbufferSurface || !real_egl_create_context || !real_egl_make_current ||
        !glx.XGetGeometry || !glx.XGetVisualInfo || !glx.XCreateImage || !glx.XPutImage ||
        !glx.XCreateGC || !glx.XFree)
        goto fail;
    glx.dpy = glx.GetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (glx.dpy == EGL_NO_DISPLAY || !glx.Initialize(glx.dpy, NULL, NULL))
        goto fail;
    if (!glx.ChooseConfig(glx.dpy, attrs, &glx.cfg, 1, &n) || n < 1)
        goto fail;
    if (glx.BindAPI)
        glx.BindAPI(EGL_OPENGL_ES_API);
    glx.ReadPixels = (void *)((void *(*)(const char *))real_egl_getproc)("glReadPixels");
    glx.GetIntegerv = (void *)((void *(*)(const char *))real_egl_getproc)("glGetIntegerv");
    glx.BindFramebuffer = (void *)((void *(*)(const char *))real_egl_getproc)("glBindFramebuffer");
    glx.BindBuffer = (void *)((void *(*)(const char *))real_egl_getproc)("glBindBuffer");
    glx.PixelStorei = (void *)((void *(*)(const char *))real_egl_getproc)("glPixelStorei");
    glx.Finish = (void *)((void *(*)(const char *))real_egl_getproc)("glFinish");
    if (!glx.ReadPixels || !glx.GetIntegerv || !glx.BindFramebuffer)
        goto fail;
    /* Desktop GL identity and the fixed-function layer for every context. */
    enter_desktop_mode();
    glx.ready = 1;
    pthread_mutex_unlock(&glx.lock);
    shim_trace("glx: ready on the surfaceless EGL display\n");
    return 1;
fail:
    glx.failed = 1;
    pthread_mutex_unlock(&glx.lock);
    shim_trace("glx: EGL/Xlib setup failed\n");
    return 0;
}

static void glx_surface_free_image(struct GlxSurface *s)
{
    if (s->image && glx.XFree)
        glx.XFree(s->image); /* the struct only: its data is ours */
    s->image = NULL;
    free(s->image_data);
    s->image_data = NULL;
    free(s->pixels);
    s->pixels = NULL;
}

static int glx_surface_size(struct GlxSurface *s, int w, int h)
{
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (s->egl != EGL_NO_SURFACE && s->w == w && s->h == h)
        return 1;
    EGLint attrs[] = { EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE };
    EGLSurface surf = glx.CreatePbufferSurface(glx.dpy, glx.cfg, attrs);
    if (surf == EGL_NO_SURFACE)
        return 0;
    if (s->egl != EGL_NO_SURFACE)
        glx.DestroySurface(glx.dpy, s->egl);
    glx_surface_free_image(s);
    s->egl = surf;
    s->w = w;
    s->h = h;
    return 1;
}

/* The surface of a drawable, made on first use at the window's size. */
static struct GlxSurface *glx_surface(Display *dpy, XID xid)
{
    struct GlxSurface *s;
    pthread_mutex_lock(&glx.lock);
    for (s = glx.surfaces; s; s = s->next)
        if (s->xid == xid)
            break;
    pthread_mutex_unlock(&glx.lock);
    if (s)
        return s;
    Window root;
    int x, y;
    unsigned w = 640, h = 480, border, depth;
    if (dpy && !glx.XGetGeometry(dpy, xid, &root, &x, &y, &w, &h, &border, &depth))
        w = 640, h = 480;
    s = calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    s->xid = xid;
    s->egl = EGL_NO_SURFACE;
    if (!glx_surface_size(s, (int)w, (int)h)) {
        free(s);
        return NULL;
    }
    pthread_mutex_lock(&glx.lock);
    s->next = glx.surfaces;
    glx.surfaces = s;
    pthread_mutex_unlock(&glx.lock);
    return s;
}

static void glx_surface_drop(XID xid)
{
    pthread_mutex_lock(&glx.lock);
    for (struct GlxSurface **p = &glx.surfaces; *p; p = &(*p)->next) {
        if ((*p)->xid == xid) {
            struct GlxSurface *s = *p;
            *p = s->next;
            if (s->egl != EGL_NO_SURFACE)
                glx.DestroySurface(glx.dpy, s->egl);
            glx_surface_free_image(s);
            free(s);
            break;
        }
    }
    pthread_mutex_unlock(&glx.lock);
}

/* --- Visuals and configs ------------------------------------------------- */

static XVisualInfo *glx_visual(Display *dpy, int screen)
{
    XVisualInfo tmpl;
    int n = 0;
    memset(&tmpl, 0, sizeof(tmpl));
    tmpl.screen = screen;
    tmpl.depth = 24;
    tmpl.c_class = 4; /* TrueColor */
    XVisualInfo *v = glx.XGetVisualInfo(dpy, 0x2 | 0x4 | 0x8, &tmpl, &n);
    if (!v || n < 1) {
        tmpl.depth = 32;
        v = glx.XGetVisualInfo(dpy, 0x2 | 0x4 | 0x8, &tmpl, &n);
    }
    return v;
}

static int glx_attrib(Display *dpy, int attr, int *value)
{
    switch (attr) {
    case GLX_USE_GL: case GLX_RGBA: case GLX_DOUBLEBUFFER: case GLX_X_RENDERABLE:
        *value = 1; return 0;
    case GLX_BUFFER_SIZE: *value = 32; return 0;
    case GLX_RED_SIZE: case GLX_GREEN_SIZE: case GLX_BLUE_SIZE: case GLX_ALPHA_SIZE:
        *value = 8; return 0;
    case GLX_DEPTH_SIZE: *value = 24; return 0;
    case GLX_STENCIL_SIZE: *value = 8; return 0;
    case GLX_LEVEL: case GLX_STEREO: case GLX_AUX_BUFFERS: case GLX_SAMPLE_BUFFERS:
    case GLX_SAMPLES: case GLX_ACCUM_RED_SIZE: case GLX_ACCUM_GREEN_SIZE:
    case GLX_ACCUM_BLUE_SIZE: case GLX_ACCUM_ALPHA_SIZE: case GLX_FRAMEBUFFER_SRGB_CAPABLE_ARB:
        *value = 0; return 0;
    case GLX_CONFIG_CAVEAT: case GLX_TRANSPARENT_TYPE: *value = GLX_NONE; return 0;
    case GLX_X_VISUAL_TYPE: *value = GLX_TRUE_COLOR; return 0;
    case GLX_DRAWABLE_TYPE: *value = GLX_WINDOW_BIT | GLX_PBUFFER_BIT; return 0;
    case GLX_RENDER_TYPE: *value = GLX_RGBA_BIT; return 0;
    case GLX_FBCONFIG_ID: *value = glx_config.id; return 0;
    case GLX_MAX_PBUFFER_WIDTH: case GLX_MAX_PBUFFER_HEIGHT: *value = 4096; return 0;
    case GLX_MAX_PBUFFER_PIXELS: *value = 4096 * 4096; return 0;
    case GLX_VISUAL_ID: {
        XVisualInfo *v = dpy ? glx_visual(dpy, glx.XDefaultScreen ? glx.XDefaultScreen(dpy) : 0) : NULL;
        *value = v ? (int)v->visualid : 0;
        if (v) glx.XFree(v);
        return 0;
    }
    default:
        return GLX_BAD_ATTRIBUTE;
    }
}

SHIM_EXPORT(int, glXQueryExtension, (Display *dpy, int *error_base, int *event_base))
{
    if (error_base) *error_base = 0;
    if (event_base) *event_base = 0;
    return glx_init();
}

SHIM_EXPORT(int, glXQueryVersion, (Display *dpy, int *major, int *minor))
{
    if (major) *major = 1;
    if (minor) *minor = 4;
    return glx_init();
}

SHIM_EXPORT(const char *, glXQueryExtensionsString, (Display *dpy, int screen))
{ return GLX_EXT_STRING; }

static const char *glx_string(int name)
{
    return name == GLX_VENDOR ? "nuubOS" : name == GLX_VERSION ? "1.4" :
           name == GLX_EXTENSIONS ? GLX_EXT_STRING : NULL;
}
SHIM_EXPORT(const char *, glXGetClientString, (Display *dpy, int name))
{ return glx_string(name); }
SHIM_EXPORT(const char *, glXQueryServerString, (Display *dpy, int screen, int name))
{ return glx_string(name); }

SHIM_EXPORT(XVisualInfo *, glXChooseVisual, (Display *dpy, int screen, int *attribs))
{
    if (!glx_init())
        return NULL;
    return glx_visual(dpy, screen);
}

SHIM_EXPORT(int, glXGetConfig, (Display *dpy, XVisualInfo *vis, int attrib, int *value))
{
    if (!value)
        return GLX_BAD_ATTRIBUTE;
    return glx_attrib(dpy, attrib, value);
}

static GLXFBConfig *glx_one_config(int *n)
{
    GLXFBConfig *list = malloc(sizeof(*list)); /* the app frees it with XFree() */
    if (list)
        list[0] = &glx_config;
    if (n)
        *n = list ? 1 : 0;
    return list;
}

SHIM_EXPORT(GLXFBConfig *, glXChooseFBConfig, (Display *dpy, int screen, const int *attribs, int *n))
{
    if (!glx_init()) {
        if (n) *n = 0;
        return NULL;
    }
    return glx_one_config(n);
}

SHIM_EXPORT(GLXFBConfig *, glXGetFBConfigs, (Display *dpy, int screen, int *n))
{ return glXChooseFBConfig(dpy, screen, NULL, n); }

SHIM_EXPORT(int, glXGetFBConfigAttrib, (Display *dpy, GLXFBConfig cfg, int attr, int *value))
{
    if (!value)
        return GLX_BAD_ATTRIBUTE;
    return glx_attrib(dpy, attr, value);
}

SHIM_EXPORT(XVisualInfo *, glXGetVisualFromFBConfig, (Display *dpy, GLXFBConfig cfg))
{
    if (!glx_init())
        return NULL;
    return glx_visual(dpy, glx.XDefaultScreen ? glx.XDefaultScreen(dpy) : 0);
}

/* --- Contexts -------------------------------------------------------------- */

static GLXContext glx_context(GLXContext share)
{
    if (!glx_init())
        return NULL;
    struct GlxContext *c = calloc(1, sizeof(*c));
    if (!c)
        return NULL;
    static const EGLint attrs[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE };
    c->egl = shim_eglCreateContext(glx.dpy, glx.cfg, share ? share->egl : EGL_NO_CONTEXT, attrs);
    if (c->egl == EGL_NO_CONTEXT) {
        free(c);
        shim_trace("glx: no GLES context\n");
        return NULL;
    }
    return c;
}

SHIM_EXPORT(GLXContext, glXCreateContext, (Display *dpy, XVisualInfo *vis, GLXContext share, int direct))
{ return glx_context(share); }

SHIM_EXPORT(GLXContext, glXCreateNewContext, (Display *dpy, GLXFBConfig cfg, int type, GLXContext share, int direct))
{ return glx_context(share); }

SHIM_EXPORT(GLXContext, glXCreateContextAttribsARB, (Display *dpy, GLXFBConfig cfg, GLXContext share, int direct, const int *attribs))
{ return glx_context(share); }

SHIM_EXPORT(void, glXDestroyContext, (Display *dpy, GLXContext ctx))
{
    if (!ctx)
        return;
    if (ctx == glx_current) {
        shim_eglMakeCurrent(glx.dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        glx_current = NULL;
        glx_current_draw = glx_current_read = 0;
    }
    shim_eglDestroyContext(glx.dpy, ctx->egl);
    free(ctx);
}

SHIM_EXPORT(int, glXMakeContextCurrent, (Display *dpy, GLXDrawable draw, GLXDrawable read, GLXContext ctx))
{
    if (!glx_init())
        return 0;
    if (!ctx) {
        shim_eglMakeCurrent(glx.dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        glx_current = NULL;
        glx_current_draw = glx_current_read = 0;
        glx_current_dpy = NULL;
        return 1;
    }
    struct GlxSurface *d = draw ? glx_surface(dpy, draw) : NULL;
    struct GlxSurface *r = read ? (read == draw ? d : glx_surface(dpy, read)) : d;
    EGLSurface de = d ? d->egl : EGL_NO_SURFACE;
    EGLSurface re = r ? r->egl : de;
    if (!shim_eglMakeCurrent(glx.dpy, de, re, ctx->egl))
        return 0;
    glx_current = ctx;
    glx_current_draw = draw;
    glx_current_read = read ? read : draw;
    glx_current_dpy = dpy;
    return 1;
}

SHIM_EXPORT(int, glXMakeCurrent, (Display *dpy, GLXDrawable draw, GLXContext ctx))
{ return glXMakeContextCurrent(dpy, draw, draw, ctx); }

SHIM_EXPORT(GLXContext, glXGetCurrentContext, (void)) { return glx_current; }
SHIM_EXPORT(GLXDrawable, glXGetCurrentDrawable, (void)) { return glx_current_draw; }
SHIM_EXPORT(GLXDrawable, glXGetCurrentReadDrawable, (void)) { return glx_current_read; }
SHIM_EXPORT(Display *, glXGetCurrentDisplay, (void)) { return glx_current_dpy; }
SHIM_EXPORT(int, glXIsDirect, (Display *dpy, GLXContext ctx)) { return 1; }
SHIM_EXPORT(void, glXCopyContext, (Display *dpy, GLXContext src, GLXContext dst, unsigned long mask)) {}
SHIM_EXPORT(int, glXQueryContext, (Display *dpy, GLXContext ctx, int attr, int *value))
{
    if (!value)
        return GLX_BAD_ATTRIBUTE;
    if (attr == GLX_FBCONFIG_ID) { *value = glx_config.id; return 0; }
    if (attr == GLX_RENDER_TYPE) { *value = GLX_RGBA_TYPE; return 0; }
    if (attr == 0x800C /* GLX_SCREEN */) { *value = 0; return 0; }
    return GLX_BAD_ATTRIBUTE;
}

/* --- Drawables --------------------------------------------------------------- */

SHIM_EXPORT(GLXWindow, glXCreateWindow, (Display *dpy, GLXFBConfig cfg, Window win, const int *attribs))
{ return win; }
SHIM_EXPORT(void, glXDestroyWindow, (Display *dpy, GLXWindow win)) { glx_surface_drop(win); }

SHIM_EXPORT(GLXPbuffer, glXCreatePbuffer, (Display *dpy, GLXFBConfig cfg, const int *attribs))
{
    if (!glx_init())
        return 0;
    int w = 1, h = 1;
    for (int i = 0; attribs && attribs[i] && i < 64; i += 2) {
        if (attribs[i] == GLX_PBUFFER_WIDTH) w = attribs[i + 1];
        else if (attribs[i] == GLX_PBUFFER_HEIGHT) h = attribs[i + 1];
    }
    struct GlxSurface *s = calloc(1, sizeof(*s));
    if (!s)
        return 0;
    s->egl = EGL_NO_SURFACE;
    s->is_pbuffer = 1;
    if (!glx_surface_size(s, w, h)) {
        free(s);
        return 0;
    }
    pthread_mutex_lock(&glx.lock);
    s->xid = ++glx.next_pbuffer;
    s->next = glx.surfaces;
    glx.surfaces = s;
    pthread_mutex_unlock(&glx.lock);
    return s->xid;
}
SHIM_EXPORT(void, glXDestroyPbuffer, (Display *dpy, GLXPbuffer pb)) { glx_surface_drop(pb); }

SHIM_EXPORT(GLXPixmap, glXCreateGLXPixmap, (Display *dpy, XVisualInfo *vis, Pixmap pm)) { return 0; }
SHIM_EXPORT(GLXPixmap, glXCreatePixmap, (Display *dpy, GLXFBConfig cfg, Pixmap pm, const int *a)) { return 0; }
SHIM_EXPORT(void, glXDestroyGLXPixmap, (Display *dpy, GLXPixmap pm)) {}
SHIM_EXPORT(void, glXDestroyPixmap, (Display *dpy, GLXPixmap pm)) {}

SHIM_EXPORT(void, glXQueryDrawable, (Display *dpy, GLXDrawable draw, int attr, unsigned *value))
{
    struct GlxSurface *s = glx_init() ? glx_surface(dpy, draw) : NULL;
    if (!value)
        return;
    *value = 0;
    if (s && (attr == GLX_WIDTH || attr == GLX_PBUFFER_WIDTH)) *value = (unsigned)s->w;
    else if (s && (attr == GLX_HEIGHT || attr == GLX_PBUFFER_HEIGHT)) *value = (unsigned)s->h;
    else if (attr == 0x20F1 /* GLX_SWAP_INTERVAL_EXT */) *value = (unsigned)glx.interval;
    else if (attr == 0x20F2 /* GLX_MAX_SWAP_INTERVAL_EXT */) *value = 4;
}

SHIM_EXPORT(void, glXSelectEvent, (Display *dpy, GLXDrawable d, unsigned long mask)) {}
SHIM_EXPORT(void, glXGetSelectedEvent, (Display *dpy, GLXDrawable d, unsigned long *mask))
{ if (mask) *mask = 0; }

/* --- Presenting ---------------------------------------------------------------- */

/* The pbuffer, bottom-up RGBA, into the window, top-down BGRX. */
static void glx_present(Display *dpy, struct GlxSurface *s)
{
    size_t px = (size_t)s->w * (size_t)s->h;
    if (!s->pixels) s->pixels = malloc(px * 4);
    if (!s->image_data) s->image_data = malloc(px * 4);
    if (!s->pixels || !s->image_data)
        return;
    if (!s->image) {
        XVisualInfo *v = glx_visual(dpy, glx.XDefaultScreen ? glx.XDefaultScreen(dpy) : 0);
        if (!v)
            return;
        s->image = glx.XCreateImage(dpy, v->visual, (unsigned)v->depth, 2 /* ZPixmap */, 0,
                                    s->image_data, (unsigned)s->w, (unsigned)s->h, 32, s->w * 4);
        glx.XFree(v);
        if (!s->image)
            return;
    }
    if (!s->gc)
        s->gc = glx.XCreateGC(dpy, s->xid, 0, NULL);

    GLint read_fb = 0, pack_buf = 0, pack_align = 4;
    glx.GetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fb);
    glx.GetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack_buf);
    glx.GetIntegerv(GL_PACK_ALIGNMENT, &pack_align);
    if (read_fb) glx.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    if (pack_buf && glx.BindBuffer) glx.BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    if (pack_align != 4 && glx.PixelStorei) glx.PixelStorei(GL_PACK_ALIGNMENT, 4);
    glx.ReadPixels(0, 0, s->w, s->h, GL_RGBA, GL_UNSIGNED_BYTE, s->pixels);
    if (read_fb) glx.BindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read_fb);
    if (pack_buf && glx.BindBuffer) glx.BindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack_buf);
    if (pack_align != 4 && glx.PixelStorei) glx.PixelStorei(GL_PACK_ALIGNMENT, pack_align);

    uint32_t *dst = (uint32_t *)s->image_data;
    for (int y = 0; y < s->h; y++) {
        const uint32_t *src = s->pixels + (size_t)(s->h - 1 - y) * (size_t)s->w;
        uint32_t *d = dst + (size_t)y * (size_t)s->w;
        for (int x = 0; x < s->w; x++) {
            uint32_t p = src[x]; /* bytes R G B A -> B G R X */
            d[x] = (p & 0x0000ff00u) | ((p & 0xffu) << 16) | ((p >> 16) & 0xffu);
        }
    }
    glx.XPutImage(dpy, s->xid, s->gc, s->image, 0, 0, 0, 0, (unsigned)s->w, (unsigned)s->h);
    if (glx.XFlush)
        glx.XFlush(dpy);
}

/* Vsync: one frame per 1/60 s times the swap interval (no vblank here). */
static void glx_pace(void)
{
    if (glx.interval <= 0 && g_allow_uncap)
        return;
    int interval = glx.interval > 0 ? glx.interval : 1;
    long frame_ns = 16666667L * interval;
    struct timespec now, next = glx.last_swap;
    next.tv_nsec += frame_ns;
    while (next.tv_nsec >= 1000000000L) { next.tv_nsec -= 1000000000L; next.tv_sec++; }
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec < next.tv_sec || (now.tv_sec == next.tv_sec && now.tv_nsec < next.tv_nsec)) {
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR)
            ;
        glx.last_swap = next;
    } else {
        glx.last_swap = now;
    }
}

SHIM_EXPORT(void, glXSwapBuffers, (Display *dpy, GLXDrawable draw))
{
    if (!glx.ready || !dpy)
        return;
    struct GlxSurface *s = glx_surface(dpy, draw);
    if (!s || s->is_pbuffer)
        return;
    if (draw == glx_current_draw && glx_current) {
        glx_present(dpy, s);
        /* Follow the window's size (the port resizes it or labwc maximizes
           the Xwayland window): a new pbuffer from the next frame on. */
        Window root;
        int x, y;
        unsigned w, h, border, depth;
        if (glx.XGetGeometry(dpy, draw, &root, &x, &y, &w, &h, &border, &depth) &&
            ((int)w != s->w || (int)h != s->h) && glx_surface_size(s, (int)w, (int)h))
            shim_eglMakeCurrent(glx.dpy, s->egl, s->egl, glx_current->egl);
    }
    glx_pace();
}

SHIM_EXPORT(void, glXWaitGL, (void)) { if (glx.Finish && glx_current) glx.Finish(); }
SHIM_EXPORT(void, glXWaitX, (void)) {}
SHIM_EXPORT(void, glXUseXFont, (Font font, int first, int count, int list)) {}

SHIM_EXPORT(void, glXSwapIntervalEXT, (Display *dpy, GLXDrawable d, int interval))
{ glx.interval = interval; }
SHIM_EXPORT(int, glXSwapIntervalMESA, (unsigned interval)) { glx.interval = (int)interval; return 0; }
SHIM_EXPORT(int, glXSwapIntervalSGI, (int interval)) { glx.interval = interval; return 0; }
SHIM_EXPORT(int, glXGetSwapIntervalMESA, (void)) { return glx.interval; }

/* --- Legacy GL 1.x entry points the GLX ports import (BIND_NOW: they must  */
/* exist at load). Simple forms map onto the shim's immediate mode; raster   */
/* text, selection and stipple are not drawn.                                 */

SHIM_EXPORT(void, glVertex2i, (GLint x, GLint y)) { glVertex2f((GLfloat)x, (GLfloat)y); }
SHIM_EXPORT(void, glTexCoord1f, (GLfloat s)) { glTexCoord2f(s, 0.0f); }
SHIM_EXPORT(void, glTexCoord2d, (GLdouble s, GLdouble t)) { glTexCoord2f((GLfloat)s, (GLfloat)t); }
SHIM_EXPORT(void, glRectf, (GLfloat x1, GLfloat y1, GLfloat x2, GLfloat y2))
{
    glBegin(GL_QUADS);
    glVertex2f(x1, y1); glVertex2f(x2, y1); glVertex2f(x2, y2); glVertex2f(x1, y2);
    glEnd();
}
SHIM_EXPORT(void, glRecti, (GLint x1, GLint y1, GLint x2, GLint y2))
{ glRectf((GLfloat)x1, (GLfloat)y1, (GLfloat)x2, (GLfloat)y2); }
#ifndef GL_VIEWPORT
#define GL_VIEWPORT 0x0BA2
#endif
#ifndef GL_VERTEX_ARRAY_BINDING
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#endif
#ifndef GL_TEXTURE_MIN_FILTER
#define GL_TEXTURE_MIN_FILTER 0x2801
#endif
#ifndef GL_TEXTURE_MAG_FILTER
#define GL_TEXTURE_MAG_FILTER 0x2800
#endif
#ifndef GL_NEAREST
#define GL_NEAREST 0x2600
#endif
#ifndef GL_CURRENT_PROGRAM
#define GL_CURRENT_PROGRAM 0x8B8D
#endif
#ifndef GL_ARRAY_BUFFER_BINDING
#define GL_ARRAY_BUFFER_BINDING 0x8894
#endif
#ifndef GL_ACTIVE_TEXTURE
#define GL_ACTIVE_TEXTURE 0x84E0
#endif
#ifndef GL_PIXEL_UNPACK_BUFFER_BINDING
#define GL_PIXEL_UNPACK_BUFFER_BINDING 0x88EF
#endif
#ifndef GL_PIXEL_UNPACK_BUFFER
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#endif
#ifndef GL_UNPACK_ALIGNMENT
#define GL_UNPACK_ALIGNMENT 0x0CF5
#endif
#ifndef GL_TEXTURE_BINDING_2D
#define GL_TEXTURE_BINDING_2D 0x8069
#endif
#ifndef GL_STREAM_DRAW
#define GL_STREAM_DRAW 0x88E0
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_STENCIL_TEST
#define GL_STENCIL_TEST 0x0B90
#endif
#ifndef GL_CULL_FACE
#define GL_CULL_FACE 0x0B44
#endif
#ifndef GL_TRIANGLE_STRIP
#define GL_TRIANGLE_STRIP 0x0005
#endif
#ifndef GL_MODELVIEW_MATRIX
#define GL_MODELVIEW_MATRIX 0x0BA6
#endif
#ifndef GL_PROJECTION_MATRIX
#define GL_PROJECTION_MATRIX 0x0BA7
#endif
#ifndef GL_CURRENT_COLOR
#define GL_CURRENT_COLOR 0x0B00
#endif
/* Raster text (glRasterPos + glBitmap, Search and Rescue II's fonts): the
   raster position goes through the shim's matrices into window coordinates;
   each bitmap becomes an alpha texture drawn as a window-space quad in the
   raster colour by a small program of our own, the GL state restored after. */
static __thread struct { float x, y, color[4]; int valid; } glx_raster;
static struct {
    int ready;
    GLuint prog, tex, vbo, vao;
    GLint u_color;
    void (*fn[64])(void);
} glx_bm;
enum { BM_CreateShader, BM_ShaderSource, BM_CompileShader, BM_CreateProgram, BM_AttachShader,
       BM_BindAttribLocation, BM_LinkProgram, BM_GetUniformLocation, BM_GenTextures, BM_GenBuffers,
       BM_GenVertexArrays, BM_UseProgram, BM_BindVertexArray, BM_BindBuffer, BM_BufferData,
       BM_EnableVertexAttribArray, BM_VertexAttribPointer, BM_ActiveTexture, BM_BindTexture,
       BM_TexImage2D, BM_TexParameteri, BM_Uniform4fv, BM_Viewport, BM_Enable, BM_Disable,
       BM_IsEnabled, BM_DrawArrays, BM_GetIntegerv, BM_PixelStorei, BM_Uniform1i, BM_N };
static const char *glx_bm_names[BM_N] = {
    "glCreateShader", "glShaderSource", "glCompileShader", "glCreateProgram", "glAttachShader",
    "glBindAttribLocation", "glLinkProgram", "glGetUniformLocation", "glGenTextures", "glGenBuffers",
    "glGenVertexArrays", "glUseProgram", "glBindVertexArray", "glBindBuffer", "glBufferData",
    "glEnableVertexAttribArray", "glVertexAttribPointer", "glActiveTexture", "glBindTexture",
    "glTexImage2D", "glTexParameteri", "glUniform4fv", "glViewport", "glEnable", "glDisable",
    "glIsEnabled", "glDrawArrays", "glGetIntegerv", "glPixelStorei", "glUniform1i" };
#define BM(i, type) ((type)glx_bm.fn[BM_##i])

static int glx_bm_init(void)
{
    if (glx_bm.ready)
        return glx_bm.ready > 0;
    glx_bm.ready = -1;
    if (!real_egl_getproc)
        return 0;
    for (int i = 0; i < BM_N; i++)
        if (!(glx_bm.fn[i] = (void (*)(void))((void *(*)(const char *))real_egl_getproc)(glx_bm_names[i])))
            return 0;
    static const char *vs = "#version 300 es\nin vec2 p; in vec2 t; out vec2 v;\n"
                            "void main() { v = t; gl_Position = vec4(p, 0.0, 1.0); }\n";
    static const char *fs = "#version 300 es\nprecision mediump float; in vec2 v; out vec4 o;\n"
                            "uniform sampler2D s; uniform vec4 c;\n"
                            "void main() { if (texture(s, v).a < 0.5) discard; o = c; }\n";
    GLuint v = BM(CreateShader, GLuint (*)(GLenum))(GL_VERTEX_SHADER);
    GLuint f = BM(CreateShader, GLuint (*)(GLenum))(GL_FRAGMENT_SHADER);
    BM(ShaderSource, void (*)(GLuint, GLsizei, const GLchar *const *, const GLint *))(v, 1, &vs, NULL);
    BM(ShaderSource, void (*)(GLuint, GLsizei, const GLchar *const *, const GLint *))(f, 1, &fs, NULL);
    BM(CompileShader, void (*)(GLuint))(v);
    BM(CompileShader, void (*)(GLuint))(f);
    glx_bm.prog = BM(CreateProgram, GLuint (*)(void))();
    BM(AttachShader, void (*)(GLuint, GLuint))(glx_bm.prog, v);
    BM(AttachShader, void (*)(GLuint, GLuint))(glx_bm.prog, f);
    BM(BindAttribLocation, void (*)(GLuint, GLuint, const GLchar *))(glx_bm.prog, 0, "p");
    BM(BindAttribLocation, void (*)(GLuint, GLuint, const GLchar *))(glx_bm.prog, 1, "t");
    BM(LinkProgram, void (*)(GLuint))(glx_bm.prog);
    glx_bm.u_color = BM(GetUniformLocation, GLint (*)(GLuint, const GLchar *))(glx_bm.prog, "c");
    BM(GenTextures, void (*)(GLsizei, GLuint *))(1, &glx_bm.tex);
    BM(GenBuffers, void (*)(GLsizei, GLuint *))(1, &glx_bm.vbo);
    BM(GenVertexArrays, void (*)(GLsizei, GLuint *))(1, &glx_bm.vao);
    glx_bm.ready = 1;
    return 1;
}

static void glx_raster_pos(float x, float y, float z, float w)
{
    GLfloat mv[16], pr[16], vp_f[4];
    GLint vp[4];
    shim_glGetFloatv(GL_MODELVIEW_MATRIX, mv);
    shim_glGetFloatv(GL_PROJECTION_MATRIX, pr);
    shim_glGetFloatv(GL_CURRENT_COLOR, glx_raster.color);
    shim_glGetIntegerv(GL_VIEWPORT, vp);
    (void)vp_f;
    float e[4], c[4];
    for (int i = 0; i < 4; i++)
        e[i] = mv[i] * x + mv[4 + i] * y + mv[8 + i] * z + mv[12 + i] * w;
    for (int i = 0; i < 4; i++)
        c[i] = pr[i] * e[0] + pr[4 + i] * e[1] + pr[8 + i] * e[2] + pr[12 + i] * e[3];
    if (c[3] == 0.0f) { glx_raster.valid = 0; return; }
    glx_raster.x = (float)vp[0] + (c[0] / c[3] + 1.0f) * 0.5f * (float)vp[2];
    glx_raster.y = (float)vp[1] + (c[1] / c[3] + 1.0f) * 0.5f * (float)vp[3];
    glx_raster.valid = 1;
}

SHIM_EXPORT(void, glRasterPos2f, (GLfloat x, GLfloat y)) { glx_raster_pos(x, y, 0.0f, 1.0f); }
SHIM_EXPORT(void, glRasterPos2i, (GLint x, GLint y)) { glx_raster_pos((float)x, (float)y, 0.0f, 1.0f); }
SHIM_EXPORT(void, glRasterPos3f, (GLfloat x, GLfloat y, GLfloat z)) { glx_raster_pos(x, y, z, 1.0f); }
SHIM_EXPORT(void, glWindowPos2i, (GLint x, GLint y))
{
    shim_glGetFloatv(GL_CURRENT_COLOR, glx_raster.color);
    glx_raster.x = (float)x; glx_raster.y = (float)y; glx_raster.valid = 1;
}

SHIM_EXPORT(void, glBitmap, (GLsizei w, GLsizei h, GLfloat xo, GLfloat yo, GLfloat xm, GLfloat ym, const GLubyte *bits))
{
    if (glx_raster.valid && bits && w > 0 && h > 0 && glx_current && glx_bm_init()) {
        struct GlxSurface *s = glx_surface(glx_current_dpy, glx_current_draw);
        GLint align = 4;
        BM(GetIntegerv, void (*)(GLenum, GLint *))(GL_UNPACK_ALIGNMENT, &align);
        int stride = ((w + 7) / 8 + align - 1) / align * align;
        uint8_t *rgba = malloc((size_t)w * (size_t)h * 4);
        if (s && rgba) {
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    int on = bits[y * stride + x / 8] & (0x80 >> (x % 8));
                    uint8_t *p = rgba + ((size_t)y * w + x) * 4;
                    p[0] = p[1] = p[2] = 255;
                    p[3] = on ? 255 : 0;
                }
            GLint prog, vao, abuf, atex, tex0, vp[4], unpack_buf = 0, unpack_align = 4;
            void (*geti)(GLenum, GLint *) = BM(GetIntegerv, void (*)(GLenum, GLint *));
            GLboolean (*ison)(GLenum) = BM(IsEnabled, GLboolean (*)(GLenum));
            geti(GL_CURRENT_PROGRAM, &prog);
            geti(GL_VERTEX_ARRAY_BINDING, &vao);
            geti(GL_ARRAY_BUFFER_BINDING, &abuf);
            geti(GL_ACTIVE_TEXTURE, &atex);
            geti(GL_VIEWPORT, vp);
            geti(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack_buf);
            geti(GL_UNPACK_ALIGNMENT, &unpack_align);
            GLboolean depth = ison(GL_DEPTH_TEST), blend = ison(GL_BLEND), cull = ison(GL_CULL_FACE),
                      stencil = ison(GL_STENCIL_TEST);
            BM(ActiveTexture, void (*)(GLenum))(GL_TEXTURE0);
            geti(GL_TEXTURE_BINDING_2D, &tex0);

            float x0 = glx_raster.x - xo, y0 = glx_raster.y - yo;
            float l = x0 / (float)s->w * 2.0f - 1.0f, r = (x0 + (float)w) / (float)s->w * 2.0f - 1.0f;
            float b = y0 / (float)s->h * 2.0f - 1.0f, t = (y0 + (float)h) / (float)s->h * 2.0f - 1.0f;
            float quad[] = { l, b, 0, 0,  r, b, 1, 0,  l, t, 0, 1,  r, t, 1, 1 };
            BM(UseProgram, void (*)(GLuint))(glx_bm.prog);
            BM(BindVertexArray, void (*)(GLuint))(glx_bm.vao);
            BM(BindBuffer, void (*)(GLenum, GLuint))(GL_ARRAY_BUFFER, glx_bm.vbo);
            BM(BufferData, void (*)(GLenum, GLsizeiptr, const void *, GLenum))(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
            BM(EnableVertexAttribArray, void (*)(GLuint))(0);
            BM(EnableVertexAttribArray, void (*)(GLuint))(1);
            BM(VertexAttribPointer, void (*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *))(0, 2, GL_FLOAT, GL_FALSE, 16, (void *)0);
            BM(VertexAttribPointer, void (*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *))(1, 2, GL_FLOAT, GL_FALSE, 16, (void *)8);
            BM(BindTexture, void (*)(GLenum, GLuint))(GL_TEXTURE_2D, glx_bm.tex);
            if (unpack_buf) BM(BindBuffer, void (*)(GLenum, GLuint))(GL_PIXEL_UNPACK_BUFFER, 0);
            BM(PixelStorei, void (*)(GLenum, GLint))(GL_UNPACK_ALIGNMENT, 1);
            BM(TexImage2D, void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *))(
                GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            BM(TexParameteri, void (*)(GLenum, GLenum, GLint))(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            BM(TexParameteri, void (*)(GLenum, GLenum, GLint))(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            BM(Uniform4fv, void (*)(GLint, GLsizei, const GLfloat *))(glx_bm.u_color, 1, glx_raster.color);
            BM(Viewport, void (*)(GLint, GLint, GLsizei, GLsizei))(0, 0, s->w, s->h);
            void (*dis)(GLenum) = BM(Disable, void (*)(GLenum));
            void (*en)(GLenum) = BM(Enable, void (*)(GLenum));
            dis(GL_DEPTH_TEST); dis(GL_BLEND); dis(GL_CULL_FACE); dis(GL_STENCIL_TEST);
            BM(DrawArrays, void (*)(GLenum, GLint, GLsizei))(GL_TRIANGLE_STRIP, 0, 4);
            if (depth) en(GL_DEPTH_TEST);
            if (blend) en(GL_BLEND);
            if (cull) en(GL_CULL_FACE);
            if (stencil) en(GL_STENCIL_TEST);
            BM(Viewport, void (*)(GLint, GLint, GLsizei, GLsizei))(vp[0], vp[1], vp[2], vp[3]);
            BM(PixelStorei, void (*)(GLenum, GLint))(GL_UNPACK_ALIGNMENT, unpack_align);
            if (unpack_buf) BM(BindBuffer, void (*)(GLenum, GLuint))(GL_PIXEL_UNPACK_BUFFER, (GLuint)unpack_buf);
            BM(BindTexture, void (*)(GLenum, GLuint))(GL_TEXTURE_2D, (GLuint)tex0);
            BM(ActiveTexture, void (*)(GLenum))((GLenum)atex);
            BM(BindBuffer, void (*)(GLenum, GLuint))(GL_ARRAY_BUFFER, (GLuint)abuf);
            BM(BindVertexArray, void (*)(GLuint))((GLuint)vao);
            BM(UseProgram, void (*)(GLuint))((GLuint)prog);
        }
        free(rgba);
    }
    glx_raster.x += xm;
    glx_raster.y += ym;
}
#undef BM
SHIM_EXPORT(void, glPixelZoom, (GLfloat x, GLfloat y)) {}
SHIM_EXPORT(void, glPrioritizeTextures, (GLsizei n, const GLuint *t, const GLfloat *p)) {}
SHIM_EXPORT(GLint, glRenderMode, (GLenum mode)) { return 0; }
SHIM_EXPORT(void, glSelectBuffer, (GLsizei n, GLuint *buf)) {}
SHIM_EXPORT(void, glInitNames, (void)) {}
SHIM_EXPORT(void, glLoadName, (GLuint n)) {}
SHIM_EXPORT(void, glPushName, (GLuint n)) {}
SHIM_EXPORT(void, glPopName, (void)) {}
SHIM_EXPORT(void, glLineStipple, (GLint f, GLushort p)) {}
SHIM_EXPORT(void, glPushClientAttrib, (GLbitfield mask)) {}
SHIM_EXPORT(void, glPopClientAttrib, (void)) {}
SHIM_EXPORT(void, glGetTexEnviv, (GLenum target, GLenum pname, GLint *v)) { if (v) *v = 0; }
SHIM_EXPORT(void, glGetTexEnvfv, (GLenum target, GLenum pname, GLfloat *v)) { if (v) *v = 0.0f; }

/* glXGetProcAddress and the dlsym/eglGetProcAddress hooks (shim_lookup_gl). */
static void *glx_lookup(const char *name)
{
#define G(n) if (!strcmp(name, #n)) return (void *)n
    G(glXQueryExtension); G(glXQueryVersion); G(glXQueryExtensionsString);
    G(glXGetClientString); G(glXQueryServerString); G(glXChooseVisual); G(glXGetConfig);
    G(glXChooseFBConfig); G(glXGetFBConfigs); G(glXGetFBConfigAttrib);
    G(glXGetVisualFromFBConfig); G(glXCreateContext); G(glXCreateNewContext);
    G(glXCreateContextAttribsARB); G(glXDestroyContext); G(glXMakeCurrent);
    G(glXMakeContextCurrent); G(glXGetCurrentContext); G(glXGetCurrentDrawable);
    G(glXGetCurrentReadDrawable); G(glXGetCurrentDisplay); G(glXIsDirect);
    G(glXCopyContext); G(glXQueryContext); G(glXCreateWindow); G(glXDestroyWindow);
    G(glXCreatePbuffer); G(glXDestroyPbuffer); G(glXCreateGLXPixmap); G(glXCreatePixmap);
    G(glXDestroyGLXPixmap); G(glXDestroyPixmap); G(glXQueryDrawable); G(glXSelectEvent);
    G(glXGetSelectedEvent); G(glXSwapBuffers); G(glXWaitGL); G(glXWaitX); G(glXUseXFont);
    G(glXSwapIntervalEXT); G(glXSwapIntervalMESA); G(glXSwapIntervalSGI);
    G(glXGetSwapIntervalMESA); G(glXGetProcAddress); G(glXGetProcAddressARB);
    G(glVertex2i); G(glTexCoord1f); G(glTexCoord2d); G(glRectf); G(glRecti);
    G(glRasterPos2f); G(glRasterPos2i); G(glRasterPos3f); G(glWindowPos2i); G(glBitmap); G(glPixelZoom); G(glPrioritizeTextures);
    G(glRenderMode); G(glSelectBuffer); G(glInitNames); G(glLoadName); G(glPushName);
    G(glPopName); G(glLineStipple); G(glPushClientAttrib); G(glPopClientAttrib);
    G(glGetTexEnviv); G(glGetTexEnvfv);
#undef G
    return NULL;
}

SHIM_EXPORT(void *, glXGetProcAddress, (const GLubyte *name))
{
    if (!name)
        return NULL;
    void *fn = glx_lookup((const char *)name);
    return fn ? fn : shim_eglGetProcAddress((const char *)name);
}
SHIM_EXPORT(void *, glXGetProcAddressARB, (const GLubyte *name))
{ return glXGetProcAddress(name); }
