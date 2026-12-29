/* From birdOS (github.com/danielbuva/birdOS, GPL-2.0-or-later).
 * nuubOS: EMU-22, Mesa patch 0021. */
/* On a handheld: is every picture right that a program sends to the graphics chip, and
 * how long does sending take? (mesa-upload.patch, docs/MESA_UPLOAD.md)
 *
 *   mesa-upload-unit SECONDS [wrong]    textures of every size of pixel, whole and in parts, with rows
 *                                       of any length, layers and smaller levels, also ones the chip
 *                                       still draws with; every pixel is read back and compared.
 *                                       `wrong` spoils one, which must be found.
 *   mesa-upload-unit time [ROUNDS]      the middle of ROUNDS uploads, in milliseconds
 *
 * Nothing is linked but the C library: aarch64-linux-gnu-gcc -O2 -o unit mesa-upload-unit.c */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define EGL_CALLS(X) X(GetPlatformDisplay) X(Initialize) X(BindAPI) X(ChooseConfig) X(CreateContext) X(MakeCurrent) X(GetError)
#define GL_CALLS(X) X(GetString) X(GetError) X(GenTextures) X(BindTexture) X(TexParameteri) X(TexStorage2D) X(TexStorage3D) X(TexSubImage2D) X(TexSubImage3D) \
    X(DeleteTextures) X(GetUniformLocation) X(Uniform3i) \
    X(GenFramebuffers) X(BindFramebuffer) X(FramebufferTexture2D) X(CheckFramebufferStatus) X(DeleteFramebuffers) \
    X(CreateShader) X(ShaderSource) X(CompileShader) X(GetShaderiv) X(CreateProgram) X(AttachShader) X(LinkProgram) \
    X(GetProgramiv) X(UseProgram) X(VertexAttribPointer) X(EnableVertexAttribArray) X(Viewport) X(DrawArrays) \
    X(ReadPixels) X(PixelStorei) X(Finish)
#define DECLARE_EGL(n) static __typeof__(egl##n) *e##n;
#define DECLARE_GL(n) static __typeof__(gl##n) *g##n;
EGL_CALLS(DECLARE_EGL)
GL_CALLS(DECLARE_GL)

static uint32_t state = 2463534242u;

static uint32_t any(uint32_t below)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state % below;
}

static uint32_t texel(uint32_t seed, uint32_t x, uint32_t y)
{
    uint32_t v = (x * 73856093u) ^ (y * 19349663u) ^ (seed * 83492791u);
    return v ^ v >> 15;
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static void die(const char *what)
{
    fprintf(stderr, "%s\n", what);
    exit(2);
}

static GLuint shader(GLenum kind, const char *text)
{
    GLuint s = gCreateShader(kind);
    GLint ok = 0;
    gShaderSource(s, 1, &text, NULL);
    gCompileShader(s);
    gGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok)
        die("shader");
    return s;
}

static void context(void)
{
    void *egl = dlopen("libEGL.so.1", RTLD_NOW | RTLD_GLOBAL), *gl = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_GLOBAL);
    if (!egl || !gl)
        die(dlerror());
#define LOAD_EGL(n) if (!(e##n = (__typeof__(e##n))dlsym(egl, "egl" #n))) die("egl" #n);
#define LOAD_GL(n) if (!(g##n = (__typeof__(g##n))dlsym(gl, "gl" #n))) die("gl" #n);
    EGL_CALLS(LOAD_EGL)
    GL_CALLS(LOAD_GL)
    EGLDisplay d = eGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    EGLConfig config;
    EGLint n = 0, want[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE };
    EGLint version[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    if (d == EGL_NO_DISPLAY || !eInitialize(d, NULL, NULL) || !eBindAPI(EGL_OPENGL_ES_API))
        die("no display");
    eChooseConfig(d, want, &config, 1, &n);
    EGLContext c = eCreateContext(d, n ? config : EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, version);
    if (c == EGL_NO_CONTEXT || !eMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c))
        die("no context");
}

enum { SIDE = 512, KINDS = 7 };
static const struct { const char *name; GLenum inside, format, type; int bytes; } kinds[KINDS] = {
    { "RGBA8", GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4 },
    { "R8UI", GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, 1 },
    { "RG8UI", GL_RG8UI, GL_RG_INTEGER, GL_UNSIGNED_BYTE, 2 },
    { "R16UI", GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT, 2 },
    { "RGBA8UI", GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, 4 },
    { "R32UI", GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, 4 },
    { "RGBA16UI", GL_RGBA16UI, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, 8 },
};
static GLuint programs[2][2];      /* whole numbers or not, layers or not */
static GLint places[2][2];

/* What the shader makes of a texel's bytes */
static uint32_t shown(int kind, const uint8_t *p)
{
    uint32_t v = 0, w = 0;
    memcpy(&v, p, kinds[kind].bytes > 4 ? 4 : kinds[kind].bytes);
    if (kinds[kind].bytes == 8)
        memcpy(&w, p + 4, 4);
    return v ^ w;
}

static void prepare(void)
{
    for (int whole = 0; whole < 2; whole++)
        for (int layers = 0; layers < 2; layers++) {
            char text[1200];
            GLuint p = gCreateProgram();
            GLint ok = 0;
            gAttachShader(p, shader(GL_VERTEX_SHADER, "#version 300 es\n"
                "void main() { gl_Position = vec4(gl_VertexID & 1, gl_VertexID >> 1, 0.0, 0.5) * 2.0 - vec4(1.0, 1.0, 0.0, 0.0); }"));
            /* place: level, layer, bytes of a part of the texel */
            snprintf(text, sizeof text, "#version 300 es\nprecision highp float; precision highp int;\n"
                "uniform highp %ssampler2D%s t; uniform ivec3 place; out vec4 c;\n"
                "void main() { ivec2 at = ivec2(gl_FragCoord.xy) %% textureSize(t, place.x).xy; %svec4 v = texelFetch(t, %s, place.x);\n%s }",
                whole ? "u" : "", layers ? "Array" : "", whole ? "u" : "", layers ? "ivec3(at, place.y)" : "at",
                whole ? "uint w = place.z == 1 ? v.x | v.y << 8 | v.z << 16 | v.w << 24 : place.z == 2 ? (v.x | v.y << 16) ^ (v.z | v.w << 16) : v.x;\n"
                        "c = vec4(w & 255u, w >> 8 & 255u, w >> 16 & 255u, w >> 24) / 255.0;" : "c = v;");
            gAttachShader(p, shader(GL_FRAGMENT_SHADER, text));
            gLinkProgram(p);
            gGetProgramiv(p, GL_LINK_STATUS, &ok);
            if (!ok)
                die("program");
            programs[whole][layers] = p;
            places[whole][layers] = gGetUniformLocation(p, "place");
        }
}

static void draw(int kind, int layers, int level, int layer)
{
    /* parts of one byte, of two, or the whole. Missing parts read as 0, 0, 1: masked by the comparison. */
    const int part = kinds[kind].type == GL_UNSIGNED_INT ? 4 : kinds[kind].type == GL_UNSIGNED_SHORT ? 2 : 1;
    gUseProgram(programs[kind != 0][layers]);
    gUniform3i(places[kind != 0][layers], level, layer, part);
    gDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static uint32_t mask(int kind) { return kinds[kind].bytes == 1 ? 255 : kinds[kind].bytes == 2 ? 65535 : ~0u; }

static int order(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

/* As a program does that builds one large picture and sends it: the picture lies in ordinary memory, four
 * textures take turns, and each is drawn with. */
static void take_time(int rounds)
{
    static const struct { int w, h, tall, kind; } cases[] = {
        { 1024, 1024, 1024, 0 }, { 1024, 500, 1024, 0 }, { 1024, 256, 1024, 0 }, { 256, 256, 256, 0 }, { 64, 64, 64, 0 }, { 32, 32, 32, 0 },
        { 512, 512, 512, 3 }, { 64, 64, 64, 3 }, { 512, 512, 512, 1 }, { 64, 64, 64, 1 } };
    uint8_t *from = malloc(1024 * 1024 * 4);
    double took[1000];
    rounds = rounds > 1000 ? 1000 : rounds;
    for (unsigned c = 0; c < sizeof cases / sizeof *cases; c++) {
        GLuint t[4];
        const int kind = cases[c].kind, w = cases[c].w, h = cases[c].h, bytes = w * h * kinds[kind].bytes;
        gGenTextures(4, t);
        for (int i = 0; i < 4; i++) {
            gBindTexture(GL_TEXTURE_2D, t[i]);
            gTexStorage2D(GL_TEXTURE_2D, 1, kinds[kind].inside, w, cases[c].tall);
            gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        }
        gPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        for (int r = -8; r < rounds; r++) {
            for (int i = 0; i < bytes; i += 16)
                *(uint32_t *)(from + i) = i * 2654435761u + r;
            gBindTexture(GL_TEXTURE_2D, t[r & 3]);
            const double start = now();
            gTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, kinds[kind].format, kinds[kind].type, from);
            if (r >= 0)
                took[r] = (now() - start) * 1e3;
            draw(kind, 0, 0, 0);
            if ((r & 7) == 7)
                gFinish();
        }
        qsort(took, rounds, sizeof *took, order);
        printf("{\"picture\": \"%s\", \"w\": %d, \"h\": %d, \"ms\": %.4f, \"low\": %.4f, \"high\": %.4f}\n", kinds[kind].name, w, h,
               took[rounds / 2], took[rounds / 10], took[rounds * 9 / 10]);
        gDeleteTextures(4, t);
    }
}

int main(int argc, char **argv)
{
    static uint32_t picture[SIDE * SIDE];
    static uint8_t model[2][4][SIDE * SIDE * 8], from[SIDE * SIDE * 8 + 65536];    /* levels, layers */
    const int timing = argc > 1 && !strcmp(argv[1], "time"), wrong = argc > 2 && !strcmp(argv[2], "wrong");
    long rounds = 0, compared = 0, faults = 0, uploads = 0, of[KINDS] = { 0 };
    GLuint target, frame;
    setvbuf(stdout, NULL, _IOLBF, 0);
    context();
    printf("{\"renderer\": \"%s\", \"version\": \"%s\"}\n", gGetString(GL_RENDERER), gGetString(GL_VERSION));
    prepare();
    gGenTextures(1, &target);
    gBindTexture(GL_TEXTURE_2D, target);
    gTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, SIDE, SIDE);
    gGenFramebuffers(1, &frame);
    gBindFramebuffer(GL_FRAMEBUFFER, frame);
    gFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
    if (gCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        die("target");
    gViewport(0, 0, SIDE, SIDE);
    if (timing) {
        take_time(argc > 2 ? atoi(argv[2]) : 60);
        return 0;
    }
    for (const double end = now() + (argc > 1 ? atof(argv[1]) : 10); now() < end; rounds++) {
        const int kind = any(KINDS), bytes = kinds[kind].bytes, layers = any(4) ? 1 : 2 + any(3), levels = 1 + any(2);
        const GLenum shape = layers > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
        const int w = any(3) ? 16 << any(6) : 2 + any(SIDE - 1), h = any(3) ? 16 << any(6) : 2 + any(SIDE - 1);
        GLuint t;
        gGenTextures(1, &t);
        gBindTexture(shape, t);
        gTexParameteri(shape, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
        gTexParameteri(shape, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        if (layers > 1)
            gTexStorage3D(shape, levels, kinds[kind].inside, w, h, layers);
        else
            gTexStorage2D(shape, levels, kinds[kind].inside, w, h);
        for (int step = 0, steps = 2 + any(12); step < steps; step++) {
            const int level = any(levels), wide = w >> level, high = h >> level, all = step < levels || any(3) == 0;
            const int at = step < levels ? step : level, lw = step < levels ? w >> step : wide, lh = step < levels ? h >> step : high;
            const int x = all ? 0 : any(lw), y = all ? 0 : any(lh), uw = all ? lw : 1 + any(lw - x), uh = all ? lh : 1 + any(lh - y);
            const int z = all && step < levels ? 0 : any(layers), uz = all && step < levels ? layers : 1 + any(layers - z);
            const int longer = any(2) ? any(20) : 0, align = 1 << any(4);
            const int row = ((uw + longer) * bytes + align - 1) / align * align;
            if ((long)row * uh * uz > (long)sizeof from)
                continue;
            const uint32_t seed = any(1u << 30);
            for (int i = 0; i < row * uh * uz; i += 4) {
                const uint32_t v = texel(seed, i, uz);
                memcpy(from + i, &v, 4);
            }
            for (int k = 0; k < uz; k++)
                for (int j = 0; j < uh; j++)
                    memcpy(model[at][z + k] + ((y + j) * lw + x) * bytes, from + (k * uh + j) * row, uw * bytes);
            if (wrong && rounds == 3)
                model[at][z][(y * lw + x) * bytes] ^= 1;
            gPixelStorei(GL_UNPACK_ALIGNMENT, align);
            gPixelStorei(GL_UNPACK_ROW_LENGTH, longer || any(2) ? uw + longer : 0);
            if (layers > 1)
                gTexSubImage3D(shape, at, x, y, z, uw, uh, uz, kinds[kind].format, kinds[kind].type, from);
            else
                gTexSubImage2D(shape, at, x, y, uw, uh, kinds[kind].format, kinds[kind].type, from);
            memset(from, 0xa5, 4096);             /* what is sent must not be needed any more */
            uploads++;
            if (step < levels - 1)
                continue;
            if (step < steps - 1 && any(3)) {     /* the next upload finds the texture in use */
                draw(kind, layers > 1, any(levels), any(layers));
                continue;
            }
            const int see = any(levels), layer = any(layers), sw = w >> see, sh = h >> see;
            draw(kind, layers > 1, see, layer);
            gReadPixels(0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE, picture);
            long bad = 0;
            for (int j = 0; j < SIDE; j++)
                for (int i = 0; i < SIDE; i++)
                    bad += (picture[j * SIDE + i] & mask(kind)) != (shown(kind, model[see][layer] + ((j % sh) * sw + i % sw) * bytes) & mask(kind));
            compared += (long)SIDE * SIDE;
            of[kind]++;
            if (bad && faults < 5 * (long)SIDE * SIDE)
                printf("WRONG round %ld step %d: %ld pixels, %s %dx%d, level %d of %d, layer %d of %d\n", rounds, step, bad, kinds[kind].name, w, h, see, levels, layer, layers);
            faults += bad;
        }
        gDeleteTextures(1, &t);
        const GLenum error = gGetError();
        if (error) {
            printf("WRONG round %ld: GL error 0x%x\n", rounds, error);
            faults++;
        }
    }
    printf("%s: %ld textures, %ld uploads, %ld pixels compared, %ld wrong. Pictures of each kind:", faults ? "FAILED" : "ok", rounds, uploads, compared, faults);
    for (int i = 0; i < KINDS; i++)
        printf(" %s %ld", kinds[i].name, of[i]);
    printf("\n");
    return faults != 0;
}
