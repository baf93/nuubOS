/* SPDX-License-Identifier: GPL-2.0-or-later
 * What the mesa-*-pixels.c programs share: OpenGL ES 3 without a window, loaded at run time, and the verdict.
 * A program leaves with 0 if all pictures are right, 1 if one is wrong, 2 if the test itself failed. */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GL_CALLS(X) X(ActiveTexture) X(AttachShader) X(BeginTransformFeedback) X(BindBuffer) X(BindBufferBase) X(BindBufferRange) \
    X(BindFramebuffer) X(BindRenderbuffer) X(BindTexture) X(BindVertexArray) X(BufferData) X(BufferSubData) X(CheckFramebufferStatus) X(Clear) X(ClearColor) X(ClearDepthf) \
    X(ClearStencil) X(ColorMask) X(CompileShader) X(CreateProgram) X(CreateShader) X(DeleteTextures) X(DepthFunc) \
    X(DepthMask) X(Disable) X(DrawArrays) X(DrawArraysInstanced) X(DrawElementsInstanced) X(Enable) \
    X(EnableVertexAttribArray) X(EndTransformFeedback) X(Finish) X(FramebufferRenderbuffer) X(FramebufferTexture2D) X(GenBuffers) \
    X(GenFramebuffers) X(GenRenderbuffers) X(GenTextures) X(GenVertexArrays) X(GetError) X(GetIntegerv) X(GetProgramiv) \
    X(GetShaderInfoLog) X(GetShaderiv) X(GetString) X(GetUniformLocation) X(LinkProgram) X(MapBufferRange) X(ReadPixels) \
    X(RenderbufferStorage) X(Scissor) X(ShaderSource) X(StencilFunc) X(StencilOp) X(TexParameteri) X(TexStorage2D) \
    X(TexSubImage2D) X(TransformFeedbackVaryings) X(Uniform1f) X(Uniform1i) X(Uniform2f) X(Uniform4f) X(UnmapBuffer) X(UseProgram) X(VertexAttribDivisor) \
    X(VertexAttribPointer) X(Viewport)
#define DECLARE(n) static __typeof__(gl##n) *g##n __attribute__((unused));
GL_CALLS(DECLARE)

static void fail(const char *why) { fprintf(stderr, "stopped: %s\n", why); exit(2); }

static void start(void)
{
    void *egl = dlopen("libEGL.so.1", RTLD_NOW | RTLD_GLOBAL), *gl = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_GLOBAL);
    if (!egl || !gl) fail(dlerror());
#define LOAD(n) if (!(g##n = (__typeof__(g##n))dlsym(gl, "gl" #n))) fail("no gl" #n);
    GL_CALLS(LOAD)
#define E(n) __typeof__(egl##n) *e##n = (__typeof__(e##n))dlsym(egl, "egl" #n); if (!e##n) fail("no egl" #n);
    E(GetProcAddress) E(Initialize) E(BindAPI) E(ChooseConfig) E(CreateContext) E(MakeCurrent)
    EGLint n;
    EGLConfig config;
    PFNEGLGETPLATFORMDISPLAYEXTPROC display = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay d = display ? display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL) : EGL_NO_DISPLAY;
    if (d == EGL_NO_DISPLAY || !eInitialize(d, NULL, NULL) || !eBindAPI(EGL_OPENGL_ES_API)) fail("no display");
    if (!eChooseConfig(d, (EGLint[]){EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, 0, EGL_NONE}, &config, 1, &n) || n < 1) fail("no config");
    EGLContext c = eCreateContext(d, config, EGL_NO_CONTEXT, (EGLint[]){EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE});
    if (c == EGL_NO_CONTEXT || !eMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c)) fail("no context");
    printf("%s, %s\n", (const char *)gGetString(GL_RENDERER), (const char *)gGetString(GL_VERSION));
}

static GLuint program(const char *vertex, const char *fragment)
{
    GLuint p = gCreateProgram();
    GLint good;
    for (int i = 0; i < 2; i++) {
        GLuint s = gCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        gShaderSource(s, 1, i ? &fragment : &vertex, NULL);
        gCompileShader(s);
        gGetShaderiv(s, GL_COMPILE_STATUS, &good);
        if (!good) {
            char log[500];
            gGetShaderInfoLog(s, sizeof log, NULL, log);
            fail(log);
        }
        gAttachShader(p, s);
    }
    gLinkProgram(p);
    gGetProgramiv(p, GL_LINK_STATUS, &good);
    if (!good) fail("program");
    return p;
}

/* One triangle over the whole picture at depth z. */
#define WHOLE "#version 300 es\nuniform float z;\nvoid main() {\n" \
    "    vec2 at = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4.0 - 1.0;\n    gl_Position = vec4(at, z, 1.0);\n}\n"

static GLuint texture(int w, int h, int levels)
{
    GLuint t;
    gGenTextures(1, &t);
    gBindTexture(GL_TEXTURE_2D, t);
    gTexStorage2D(GL_TEXTURE_2D, levels, GL_RGBA8, w, h);
    gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, levels > 1 ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST);
    gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return t;
}

/* A framebuffer with one color picture and, if asked, a depth or depth and stencil buffer. */
static GLuint framebuffer(int w, int h, GLenum depth)
{
    GLuint f, r;
    gGenFramebuffers(1, &f);
    gBindFramebuffer(GL_FRAMEBUFFER, f);
    gFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture(w, h, 1), 0);
    if (depth) {
        gGenRenderbuffers(1, &r);
        gBindRenderbuffer(GL_RENDERBUFFER, r);
        gRenderbufferStorage(GL_RENDERBUFFER, depth, w, h);
        gFramebufferRenderbuffer(GL_FRAMEBUFFER, depth == GL_DEPTH24_STENCIL8 ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, r);
    }
    if (gCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fail("framebuffer");
    gViewport(0, 0, w, h);
    return f;
}

/* Wrong pixels of the bound framebuffer against what want() prescribes, 0xRRGGBB, each part within `off`. */
static __attribute__((unused)) int look(int w, int h, unsigned (*want)(int x, int y), int off)
{
    GLubyte *got = malloc(w * h * 4);
    int bad = 0;
    if (!got) fail("memory");
    memset(got, 85, w * h * 4);
    gReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, got);
    if (gGetError()) fail("OpenGL error");
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const GLubyte *p = got + 4 * (y * w + x);
            unsigned c = want(x, y);
            bad += abs(p[0] - (int)(c >> 16)) > off || abs(p[1] - (int)(c >> 8 & 255)) > off || abs(p[2] - (int)(c & 255)) > off;
        }
    free(got);
    return bad;
}

static int wrong, spoiled, pictures;

/* `without` is the control, the same picture made so that the fault can't touch it. */
static void verdict(const char *name, int with, int without)
{
    printf("%s: %d wrong pixels, control %d%s\n", name, with, without, with ? "  WRONG" : "");
    wrong += with != 0;
    spoiled += without != 0;
    pictures++;
}

static int finish(void)
{
    printf("COMPLETE %d, %d wrong, %d controls wrong\n", pictures, wrong, spoiled);
    return spoiled ? 2 : wrong != 0;
}
