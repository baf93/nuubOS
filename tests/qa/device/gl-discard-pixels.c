/* From birdOS (github.com/danielbuva/birdOS, GPL-2.0-or-later).
 * nuubOS: EMU-22, Mesa patch 0022. */
/* SPDX-License-Identifier: GPL-2.0-or-later
 * Does the driver keep what a program still needs when it says that it doesn't need depth, stencil or color any
 * longer (glInvalidateFramebuffer)? Four small pictures whose pixels OpenGL ES 3 prescribes, no window.
 * Beside each its control, the same without the call: a wrong control means the test or the unit is at fault.
 *    cc -O2 -std=c11 mesa-discard-pixels.c -lEGL -lGLESv2 -o mesa-discard-pixels
 *    LIBGL_DRIVERS_PATH=DRIVER ./mesa-discard-pixels       leaves with 1 if a picture is wrong */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>

enum { SIDE = 128, SQUARE = 8 };
static GLuint color, depth, where, checked;
static GLubyte got[SIDE * SIDE * 4];

static void fail(const char *why) { fprintf(stderr, "stopped: %s\n", why); exit(2); }

static GLuint shader(GLenum type, const char *text)
{
    GLuint s = glCreateShader(type);
    GLint good;
    glShaderSource(s, 1, &text, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &good);
    if (!good) fail("shader");
    return s;
}

/* The whole picture at one depth, in one color; checked: only every second square of a checkerboard. */
static GLuint program(const char *fragment)
{
    GLuint p = glCreateProgram();
    GLint good;
    glAttachShader(p, shader(GL_VERTEX_SHADER, "#version 300 es\nuniform float z;\nvoid main() {\n"
        "    vec2 at = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4.0 - 1.0;\n    gl_Position = vec4(at, z, 1.0);\n}\n"));
    glAttachShader(p, shader(GL_FRAGMENT_SHADER, fragment));
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &good);
    if (!good) fail("program");
    return p;
}

static void draw(GLuint p, float z, float r, float g, float b)
{
    glUseProgram(p);
    glUniform1f(glGetUniformLocation(p, "z"), z);
    glUniform4f(glGetUniformLocation(p, "c"), r, g, b, 1);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

static void clear(float r, float g, float b, GLbitfield what)
{
    glClearColor(r, g, b, 1);
    glClearDepthf(1);
    glClearStencil(0);
    glClear(what);
}

static void plain(void)
{
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_DEPTH_TEST);
    glColorMask(1, 1, 1, 1);
}

static void discard(int yes, GLenum a, GLenum b)
{
    if (yes) glInvalidateFramebuffer(GL_FRAMEBUFFER, b ? 2 : 1, (GLenum[]){a, b});
}

/* Wrong pixels. checker: green in the squares that are set and blue elsewhere, else green all over. */
static int look(int checker)
{
    int bad = 0;
    glReadPixels(0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE, got);
    if (glGetError()) fail("OpenGL error");
    for (int y = 0; y < SIDE; y++)
        for (int x = 0; x < SIDE; x++) {
            const GLubyte *p = got + 4 * (y * SIDE + x);
            int green = !checker || ((x / SQUARE + y / SQUARE) & 1);
            bad += p[0] != 0 || p[1] != (green ? 255 : 0) || p[2] != (green ? 0 : 255);
        }
    return bad;
}

/* A checkerboard in the stencil, finished and in memory. */
static void board(void)
{
    plain();
    clear(0, 0, 1, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 1, 255);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glColorMask(0, 0, 0, 0);
    draw(checked, 0, 1, 1, 1);
    glFinish();
    glColorMask(1, 1, 1, 1);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilFunc(GL_EQUAL, 1, 255);
}

/* Draws ask the stencil, then depth and stencil are given up: the draws before must still see the squares. */
static int stencil_before(int yes)
{
    board();
    draw(where, 0, 0, 1, 0);
    discard(yes, GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT);
    return look(1);
}

/* The color is given up, then drawn anew with nothing else changed: the new color must arrive in memory. */
static int color_after(int yes)
{
    plain();
    clear(1, 0, 0, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glFinish();
    draw(where, 0, 1, 0, 1);
    discard(yes, GL_COLOR_ATTACHMENT0, 0);
    draw(where, 0, 0, 1, 0);
    return look(0);
}

/* The same for depth: a near depth, given up and drawn again, must hold back a far draw of the next pass. */
static int depth_after(int yes)
{
    plain();
    clear(0, 1, 0, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glFinish();
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glDepthMask(1);
    draw(where, -.5f, 0, 1, 0);
    discard(yes, GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT);
    draw(where, -.5f, 0, 1, 0);
    glFinish();
    glDepthFunc(GL_LESS);
    draw(where, .5f, 1, 0, 0);
    return look(0);
}

/* Given up, then drawn anew in the next pass: a constant stencil may be assumed, but not after new squares. */
static int stencil_again(int yes)
{
    board();
    draw(where, 0, 1, 1, 0);
    discard(yes, GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT);
    glFinish();
    board();
    draw(where, 0, 0, 1, 0);
    return look(1);
}

int main(void)
{
    EGLint n;
    EGLConfig config;
    PFNEGLGETPLATFORMDISPLAYEXTPROC display = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay d = display ? display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL) : EGL_NO_DISPLAY;
    if (d == EGL_NO_DISPLAY || !eglInitialize(d, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API)) fail("no display");
    if (!eglChooseConfig(d, (EGLint[]){EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, 0, EGL_NONE}, &config, 1, &n) || n < 1) fail("no config");
    EGLContext c = eglCreateContext(d, config, EGL_NO_CONTEXT, (EGLint[]){EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE});
    if (c == EGL_NO_CONTEXT || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c)) fail("no context");
    printf("%s, %s\n", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));

    GLuint frame;
    glGenTextures(1, &color);
    glBindTexture(GL_TEXTURE_2D, color);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, SIDE, SIDE);
    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, SIDE, SIDE);
    glGenFramebuffers(1, &frame);
    glBindFramebuffer(GL_FRAMEBUFFER, frame);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fail("framebuffer");
    glViewport(0, 0, SIDE, SIDE);
    where = program("#version 300 es\nprecision highp float;\nuniform vec4 c;\nout vec4 o;\nvoid main() { o = c; }\n");
    checked = program("#version 300 es\nprecision highp float;\nuniform vec4 c;\nout vec4 o;\nvoid main() {\n"
        "    ivec2 s = ivec2(gl_FragCoord.xy) / 8;\n    if (((s.x + s.y) & 1) == 0) discard;\n    o = c;\n}\n");

    static const struct { const char *name; int (*run)(int); } tests[] = {
        {"stencil asked before", stencil_before}, {"color drawn after", color_after},
        {"depth drawn after", depth_after}, {"stencil drawn again", stencil_again}};
    int wrong = 0, spoiled = 0;
    for (int round = 0; round < 3; round++)
        for (unsigned i = 0; i < sizeof tests / sizeof *tests; i++) {
            int without = tests[i].run(0), with = tests[i].run(1);
            printf("%d %s: %d wrong pixels of %d, control %d%s\n", round, tests[i].name, with, SIDE * SIDE, without, with ? "  WRONG" : "");
            wrong += with != 0;
            spoiled += without != 0;
        }
    printf("COMPLETE %d, %d wrong, %d controls wrong\n", (int)(3 * sizeof tests / sizeof *tests), wrong, spoiled);
    return spoiled ? 2 : wrong != 0;
}
