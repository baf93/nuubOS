/* From birdOS (github.com/danielbuva/birdOS, GPL-2.0-or-later).
 * nuubOS: EMU-22, Mesa patch 0023. */
/* SPDX-License-Identifier: GPL-2.0-or-later
 * Constants that lie in a buffer (uniform blocks). For every draw the driver copies the words that a shader reads by itself.
 * Stripes, each drawn with its own constants, in the ways programs set them. Three are faults of Mesa 24.0.9: words that
 * change in a buffer that stays bound (the draws go on with the old ones), words that the graphics chip writes in the same
 * picture, and a block without a buffer. The last two end the program there, so each line is out before the next picture.
 *    cc -O2 -std=gnu11 mesa-block-pixels.c -ldl -o mesa-block-pixels
 *    LIBGL_DRIVERS_PATH=DRIVER ./mesa-block-pixels       leaves with 1 if a picture is wrong */
#include "gl-pixels.h"

enum { STRIPES = 32, HIGH = 4, SIDE = STRIPES * HIGH, WORDS = 64, APART = 512, SHAPES = 4 };

static float data[STRIPES][APART / 4];
static unsigned wanted[STRIPES];
static unsigned stripe(int x, int y) { return wanted[y / HIGH]; }
static unsigned black(int x, int y) { return 0; }

/* The words that each shader reads: next to each other, with gaps, backwards, and all of them at once. */
static const char *const reads[SHAPES] = {
    "vec3(w[3].xyz)", "vec3(w[0].w, w[7].y, w[15].z)", "vec3(w[9].z, w[4].x, w[1].y)",
    "clamp(w[2].xyz + (w[0] + w[1] + w[3] + w[4] + w[5] + w[6] + w[7] + w[8]).xyz * 0.0, 0.0, 1.0)",
};
static const int where[SHAPES][3] = {{12, 13, 14}, {3, 29, 62}, {38, 16, 5}, {8, 9, 10}};

static uint32_t state = 88172645u;
static unsigned any(void) { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state >> 8 & 255; }

static void fresh(int shape)
{
    for (int i = 0; i < STRIPES; i++) {
        for (int k = 0; k < WORDS; k++) data[i][k] = any() / 255.f;
        wanted[i] = 0;
        for (int k = 0; k < 3; k++) wanted[i] = wanted[i] << 8 | (unsigned)(data[i][where[shape][k]] * 255.f + 0.5f);
    }
}

static void draw(int i)
{
    gScissor(0, i * HIGH, SIDE, HIGH);
    gDrawArrays(GL_TRIANGLES, 0, 3);
}

int main(void)
{
    static const char *const ways[] = {"a range for each draw", "a new buffer for each draw", "changed in a buffer that stays bound", "written by the graphics chip"};
    GLuint drawn[SHAPES], plain, writer, buffers[3];
    GLint color;
    const char *out = "o";
    setvbuf(stdout, NULL, _IOLBF, 0);
    start();
    framebuffer(SIDE, SIDE, 0);
    for (int s = 0; s < SHAPES; s++) {
        char text[400];
        snprintf(text, sizeof text, "#version 300 es\nprecision highp float;\nlayout(std140) uniform Words { vec4 w[16]; };\nout vec4 o;\n"
            "void main() { o = vec4(%s, 1.0); }\n", reads[s]);
        drawn[s] = program(WHOLE, text);
    }
    plain = program(WHOLE, "#version 300 es\nprecision highp float;\nuniform vec4 c;\nout vec4 o;\nvoid main() { o = c; }\n");
    color = gGetUniformLocation(plain, "c");

    /* A program that only copies its vertices, 16 for a block */
    writer = gCreateProgram();
    for (int i = 0; i < 2; i++) {
        const char *text = i ? "#version 300 es\nvoid main() {}\n" : "#version 300 es\nlayout(location=0) in vec4 v;\nout vec4 o;\n"
            "void main() { o = v; gl_Position = vec4(2.0, 2.0, 2.0, 1.0); gl_PointSize = 1.0; }\n";
        GLuint s = gCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        gShaderSource(s, 1, &text, NULL);
        gCompileShader(s);
        gAttachShader(writer, s);
    }
    gTransformFeedbackVaryings(writer, 1, &out, GL_INTERLEAVED_ATTRIBS);
    gLinkProgram(writer);
    gGenBuffers(3, buffers);
    gBindBuffer(GL_ARRAY_BUFFER, buffers[2]);
    gEnable(GL_SCISSOR_TEST);
    gClearColor(0, 0, 0, 1);

    for (int round = 0; round < 3; round++)
        for (int way = 0; way < 4; way++)
            for (int s = 0; s < SHAPES; s++) {
                char name[99];
                snprintf(name, sizeof name, "%d %s, shader %d", round, ways[way], s);
                fresh(s);
                gUseProgram(plain);
                for (int i = 0; i < STRIPES; i++) {
                    gUniform4f(color, (wanted[i] >> 16) / 255.f, (wanted[i] >> 8 & 255) / 255.f, (wanted[i] & 255) / 255.f, 1);
                    draw(i);
                }
                int without = look(SIDE, SIDE, stripe, 1);
                gScissor(0, 0, SIDE, SIDE);
                gClear(GL_COLOR_BUFFER_BIT);
                gBindBuffer(GL_UNIFORM_BUFFER, buffers[way == 3]);
                gBufferData(GL_UNIFORM_BUFFER, sizeof data, way ? NULL : data, GL_STREAM_DRAW);
                if (way == 3) {
                    gBufferData(GL_ARRAY_BUFFER, sizeof data, data, GL_STREAM_DRAW);
                    gVertexAttribPointer(0, 4, GL_FLOAT, 0, 0, NULL);
                }
                for (int i = 0; i < STRIPES; i++) {
                    if (way == 0) {
                        gBindBufferRange(GL_UNIFORM_BUFFER, 0, buffers[0], i * APART, WORDS * 4);
                    } else if (way == 1) {
                        gBufferData(GL_UNIFORM_BUFFER, WORDS * 4, data[i], GL_STREAM_DRAW);
                        gBindBufferBase(GL_UNIFORM_BUFFER, 0, buffers[0]);
                    } else if (way == 2) {   /* once through each of the two doors */
                        if (!i) gBindBufferRange(GL_UNIFORM_BUFFER, 0, buffers[0], 0, WORDS * 4);
                        void *to = i & 1 ? gMapBufferRange(GL_UNIFORM_BUFFER, 0, WORDS * 4, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT) : NULL;
                        if (to) {
                            memcpy(to, data[i], WORDS * 4);
                            gUnmapBuffer(GL_UNIFORM_BUFFER);
                        } else {
                            gBufferSubData(GL_UNIFORM_BUFFER, 0, WORDS * 4, data[i]);
                        }
                    } else {
                        gUseProgram(writer);
                        gEnableVertexAttribArray(0);
                        gBindBufferBase(GL_UNIFORM_BUFFER, 0, 0);
                        gBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buffers[1], i * APART, WORDS * 4);
                        gBeginTransformFeedback(GL_POINTS);
                        gDrawArrays(GL_POINTS, i * APART / 16, WORDS / 4);
                        gEndTransformFeedback();
                        gBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
                        gBindBufferRange(GL_UNIFORM_BUFFER, 0, buffers[1], i * APART, WORDS * 4);
                    }
                    gUseProgram(drawn[s]);
                    draw(i);
                }
                verdict(name, look(SIDE, SIDE, stripe, 1), without);
            }
    for (int s = 0; s < SHAPES; s++) {   /* what it reads is nobody's promise, that the program goes on is */
        gBindBufferBase(GL_UNIFORM_BUFFER, 0, 0);
        gUseProgram(drawn[s]);
        for (int i = 0; i < STRIPES; i++) draw(i);
        verdict("no buffer", look(SIDE, SIDE, black, 1), 0);
    }
    return finish();
}
