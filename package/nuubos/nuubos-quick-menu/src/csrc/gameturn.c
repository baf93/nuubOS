#define _GNU_SOURCE
#include "gameturn.h"
#if __has_include(<EGL/egl.h>)
#include <dlfcn.h>
#include <drm_fourcc.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#define EGL_NO_X11
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <gbm.h>

#ifndef GPU
#define GPU "/dev/dri/renderD128"
#endif
#define SAY(...) do { fprintf(stderr, "gameturn: " __VA_ARGS__); fputc('\n', stderr); } while (0)

#define GL_FUNCS(F) \
	F(PFNGLGENTEXTURESPROC, GenTextures) F(PFNGLBINDTEXTUREPROC, BindTexture) F(PFNGLTEXPARAMETERIPROC, TexParameteri) \
	F(PFNGLDELETETEXTURESPROC, DeleteTextures) F(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) F(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
	F(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) F(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) \
	F(PFNGLVIEWPORTPROC, Viewport) F(PFNGLCLEARCOLORPROC, ClearColor) F(PFNGLCLEARPROC, Clear) F(PFNGLFLUSHPROC, Flush) \
	F(PFNGLCREATESHADERPROC, CreateShader) F(PFNGLSHADERSOURCEPROC, ShaderSource) F(PFNGLCOMPILESHADERPROC, CompileShader) \
	F(PFNGLCREATEPROGRAMPROC, CreateProgram) F(PFNGLATTACHSHADERPROC, AttachShader) F(PFNGLBINDATTRIBLOCATIONPROC, BindAttribLocation) \
	F(PFNGLLINKPROGRAMPROC, LinkProgram) F(PFNGLGETPROGRAMIVPROC, GetProgramiv) F(PFNGLUSEPROGRAMPROC, UseProgram) \
	F(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) F(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) \
	F(PFNGLDRAWARRAYSPROC, DrawArrays) F(PFNGLGETERRORPROC, GetError) F(PFNGLEGLIMAGETARGETTEXTURE2DOESPROC, EGLImageTargetTexture2DOES)
#define F(type, name) static type gl##name##_;
GL_FUNCS(F)
#undef F

static int state;	/* 0 not tried, 1 works, -1 does not */
static struct gbm_device *gbm;
static EGLDisplay dpy;
static GLuint frame, program;
static __typeof__(gbm_bo_create) *bo_create;
static __typeof__(gbm_bo_get_fd) *bo_fd;
static __typeof__(gbm_bo_get_stride) *bo_stride;
static __typeof__(gbm_bo_destroy) *bo_destroy;
static PFNEGLCREATEIMAGEKHRPROC image_new;
static PFNEGLDESTROYIMAGEKHRPROC image_drop;

static GLuint shader(GLenum kind, const char *text)
{
	GLuint s = glCreateShader_(kind);
	glShaderSource_(s, 1, &text, NULL);
	glCompileShader_(s);
	return s;
}

static bool start(void)
{
	void *g = dlopen("libgbm.so.1", RTLD_NOW), *e = dlopen("libEGL.so.1", RTLD_NOW);
	int fd = open(GPU, O_RDWR | O_CLOEXEC);
	if (!g || !e || fd < 0) { SAY("%s", !g || !e ? dlerror() : strerror(errno)); return false; }
	__typeof__(gbm_create_device) *device = dlsym(g, "gbm_create_device");
	__typeof__(eglGetProcAddress) *get = dlsym(e, "eglGetProcAddress");
	__typeof__(eglInitialize) *init = dlsym(e, "eglInitialize");
	__typeof__(eglBindAPI) *api = dlsym(e, "eglBindAPI");
	__typeof__(eglCreateContext) *context = dlsym(e, "eglCreateContext");
	__typeof__(eglMakeCurrent) *current = dlsym(e, "eglMakeCurrent");
	bo_create = dlsym(g, "gbm_bo_create");
	bo_fd = dlsym(g, "gbm_bo_get_fd");
	bo_stride = dlsym(g, "gbm_bo_get_stride");
	bo_destroy = dlsym(g, "gbm_bo_destroy");
	if (!device || !get || !init || !api || !context || !current || !bo_create || !bo_fd || !bo_stride || !bo_destroy || !(gbm = device(fd))) return false;
	PFNEGLGETPLATFORMDISPLAYEXTPROC display = (PFNEGLGETPLATFORMDISPLAYEXTPROC)get("eglGetPlatformDisplayEXT");
	image_new = (PFNEGLCREATEIMAGEKHRPROC)get("eglCreateImageKHR");
	image_drop = (PFNEGLDESTROYIMAGEKHRPROC)get("eglDestroyImageKHR");
	dpy = display ? display(EGL_PLATFORM_GBM_KHR, gbm, NULL) : EGL_NO_DISPLAY;
	if (dpy == EGL_NO_DISPLAY || !image_new || !image_drop || !init(dpy, NULL, NULL) || !api(EGL_OPENGL_ES_API)) { SAY("no EGL"); return false; }
	EGLint want[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	EGLContext c = context(dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, want);
	if (c == EGL_NO_CONTEXT || !current(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, c)) { SAY("no context"); return false; }
#define F(type, name) if (!(gl##name##_ = (type)get("gl" #name))) { SAY("no gl" #name); return false; }
	GL_FUNCS(F)
#undef F
	program = glCreateProgram_();
	glAttachShader_(program, shader(GL_VERTEX_SHADER, "attribute vec4 a; varying vec2 t; void main() { t = a.zw; gl_Position = vec4(a.xy, 0.0, 1.0); }"));
	glAttachShader_(program, shader(GL_FRAGMENT_SHADER, "#extension GL_OES_EGL_image_external : require\n"
		"precision mediump float; varying highp vec2 t; uniform samplerExternalOES p; void main() { gl_FragColor = vec4(texture2D(p, t).rgb, 1.0); }"));
	glBindAttribLocation_(program, 0, "a");
	glLinkProgram_(program);
	GLint ok = 0;
	glGetProgramiv_(program, GL_LINK_STATUS, &ok);
	if (!ok) { SAY("no program"); return false; }
	glUseProgram_(program);
	glEnableVertexAttribArray_(0);
	glGenFramebuffers_(1, &frame);
	return true;
}

static bool ready(void)
{
	if (!state) state = start() ? 1 : -1;
	return state > 0;
}

static unsigned import(const int fd[2], uint32_t format, int w, int h, const uint32_t offset[2], const uint32_t stride[2], GLenum target)
{
	bool two = format == DRM_FORMAT_NV12;
	EGLint a[] = { EGL_WIDTH, w, EGL_HEIGHT, h, EGL_LINUX_DRM_FOURCC_EXT, (EGLint)format,
		EGL_DMA_BUF_PLANE0_FD_EXT, fd[0], EGL_DMA_BUF_PLANE0_OFFSET_EXT, (EGLint)offset[0], EGL_DMA_BUF_PLANE0_PITCH_EXT, (EGLint)stride[0],
		two ? EGL_DMA_BUF_PLANE1_FD_EXT : EGL_NONE, fd[1], EGL_DMA_BUF_PLANE1_OFFSET_EXT, (EGLint)offset[1], EGL_DMA_BUF_PLANE1_PITCH_EXT, (EGLint)stride[1], EGL_NONE };
	EGLImageKHR i = image_new(dpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, a);
	GLuint t;
	if (i == EGL_NO_IMAGE_KHR) { SAY("a buffer the GPU does not take: %dx%d %.4s", w, h, (char *)&format); return 0; }
	glGenTextures_(1, &t);
	glBindTexture_(target, t);
	glTexParameteri_(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri_(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri_(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri_(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glEGLImageTargetTexture2DOES_(target, i);
	image_drop(dpy, i); /* the texture keeps it */
	if (glGetError_()) { glDeleteTextures_(1, &t); return 0; }
	return t;
}

bool turn_target(int w, int h, int *fd, uint32_t *stride, unsigned *tex)
{
	if (!ready()) return false;
	struct gbm_bo *bo = bo_create(gbm, (uint32_t)w, (uint32_t)h, GBM_FORMAT_XRGB8888, GBM_BO_USE_RENDERING | GBM_BO_USE_LINEAR);
	if (!bo) { SAY("no buffer"); return false; }
	*stride = bo_stride(bo);
	*fd = bo_fd(bo);
	bo_destroy(bo); /* the dma-buf keeps it */
	if (*fd < 0) return false;
	*tex = import((int[2]){ *fd, -1 }, DRM_FORMAT_XRGB8888, w, h, (uint32_t[2]){ 0 }, (uint32_t[2]){ *stride }, GL_TEXTURE_2D);
	return *tex != 0;
}

bool turn_picture(const struct turn_job *j)
{
	bool side = j->turn & 1;
	int w = j->w ? j->w : j->width, h = j->w ? j->h : j->height;
	int x = j->w ? j->x : (j->W - w) / 2, y = j->w ? j->y : (j->H - h) / 2;
	float v[16];
	if (!ready() || (!*j->tex && !(*j->tex = import(j->from, j->format, j->width, j->height, j->offset, j->stride, GL_TEXTURE_EXTERNAL_OES)))) return false;
	for (int i = 0; i < 4; i++) {
		float s = i & 1, t = i >> 1, a = (x + s * w) / j->W, b = (y + t * h) / j->H;
		/* Upright to the panel's way (screen_turned); its first row is GL's bottom. */
		float px = j->turn == 1 ? b : j->turn == 2 ? 1 - a : j->turn == 3 ? 1 - b : a;
		float py = j->turn == 1 ? 1 - a : j->turn == 2 ? 1 - b : j->turn == 3 ? a : b;
		v[i * 4] = px * 2 - 1; v[i * 4 + 1] = py * 2 - 1;
		v[i * 4 + 2] = s; v[i * 4 + 3] = t;
	}
	glBindFramebuffer_(GL_FRAMEBUFFER, frame);
	glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *j->to, 0);
	if (glCheckFramebufferStatus_(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { SAY("cannot draw in our buffer"); return false; }
	glViewport_(0, 0, side ? j->H : j->W, side ? j->W : j->H);
	glClearColor_(0, 0, 0, 1);
	glClear_(GL_COLOR_BUFFER_BIT);
	glBindTexture_(GL_TEXTURE_EXTERNAL_OES, *j->tex);
	glVertexAttribPointer_(0, 4, GL_FLOAT, GL_FALSE, 0, v);
	glDrawArrays_(GL_TRIANGLE_STRIP, 0, 4);
	glFlush_();
	return true;
}

void turn_forget(unsigned *tex)
{
	if (state > 0 && *tex) glDeleteTextures_(1, tex);
	*tex = 0;
}
#else	/* a console without a 3D GPU (Mini Flip): nothing here to turn with */
bool turn_target(int w, int h, int *fd, uint32_t *stride, unsigned *tex)
{
	(void)w; (void)h; (void)fd; (void)stride; (void)tex;
	return false;
}
bool turn_picture(const struct turn_job *j) { (void)j; return false; }
void turn_forget(unsigned *tex) { (void)tex; }
#endif
