/*
 * nuubOS LCD grid (GPL-3.0-or-later, LICENSING.md): sharp-shimmerless.glsl
 * plus a faint grid between the game pixels, like a handheld's LCD
 * (Video Filter "LCD Grid", nightly 3, Discord WhatPriceLJN for GBA).
 * The line is one output pixel wide at every scale, at the end of each
 * game pixel, and darkens by the share of the output pixel it covers, so
 * it never shimmers either.
 *
 * The sharp part, after the idea of zadpos' sharp-shimmerless:
 * Every output pixel takes the colour of the game pixels it covers, by
 * area: inside a game pixel it is that pixel, across a game pixel's edge
 * the two are mixed by the share each covers. Any scale, integer or not,
 * is sharp, every game pixel is as wide as its neighbours within one
 * output pixel and a scrolling picture does not shimmer (Discord,
 * Thiago 2026-11: the default filter of nightly 3). At an integer scale
 * the result is nearest neighbour. Single pass, one bilinear texture
 * fetch: negligible on Mali-G31 (filter_linear0 must be true).
 */

#if defined(VERTEX)

#if __VERSION__ >= 130
#define COMPAT_VARYING out
#define COMPAT_ATTRIBUTE in
#else
#define COMPAT_VARYING varying
#define COMPAT_ATTRIBUTE attribute
#endif

COMPAT_ATTRIBUTE vec4 VertexCoord;
COMPAT_ATTRIBUTE vec4 TexCoord;
COMPAT_VARYING vec2 vTexel;
/* Half an output pixel, in game pixels. */
COMPAT_VARYING vec2 vHalf;

uniform mat4 MVPMatrix;
uniform vec2 OutputSize;
uniform vec2 TextureSize;
uniform vec2 InputSize;

void main()
{
    gl_Position = MVPMatrix * VertexCoord;
    vTexel = TexCoord.xy * TextureSize;
    vHalf = 0.5 * InputSize / OutputSize;
}

#elif defined(FRAGMENT)

#ifdef GL_ES
/* Texel coordinates of a 1024 px texture need more than mediump. */
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
#endif

#if __VERSION__ >= 130
#define COMPAT_VARYING in
#define COMPAT_TEXTURE texture
out vec4 FragColor;
#else
#define COMPAT_VARYING varying
#define FragColor gl_FragColor
#define COMPAT_TEXTURE texture2D
#endif

uniform vec2 TextureSize;
uniform sampler2D Texture;
COMPAT_VARYING vec2 vTexel;
COMPAT_VARYING vec2 vHalf;

/* How dark the grid is: 0 none, 1 black. */
#define GRID_STRENGTH 0.25

void main()
{
    /* The output pixel covers vTexel +- vHalf. EDGE is the last game
     * pixel edge before its right (bottom) end: the pixel takes the
     * share of game pixel EDGE that it covers, the rest from EDGE - 1.
     * Without an edge inside it the share is 1 and the sample lands on
     * the centre of its own game pixel. */
    vec2 edge = floor(vTexel + vHalf);
    vec2 share = clamp((vTexel + vHalf - edge) / (2.0 * vHalf), 0.0, 1.0);

    vec3 colour = COMPAT_TEXTURE(Texture, (edge - 0.5 + share) * (1.0 / TextureSize)).rgb;
    /* Share of the output pixel under the line: one output pixel wide,
     * just before each game pixel edge (at an integer scale exactly the
     * last output pixel of every game pixel, never half of two). EDGE is
     * the first edge at or after the output pixel's start; the stronger
     * axis wins. Meant for scales of 2 and more. */
    vec2 start = vTexel - vHalf;
    vec2 next = ceil(start);
    vec2 line = clamp((min(vTexel + vHalf, next) - max(start, next - 2.0 * vHalf)) / (2.0 * vHalf), 0.0, 1.0);
    FragColor = vec4(colour * (1.0 - GRID_STRENGTH * max(line.x, line.y)), 1.0);
}

#endif
