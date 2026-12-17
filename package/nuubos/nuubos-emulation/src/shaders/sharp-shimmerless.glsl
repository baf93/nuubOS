/*
 * nuubOS sharp shimmerless (GPL-3.0-or-later, LICENSING.md), after the
 * idea of zadpos' sharp-shimmerless (libretro glsl-shaders, interpolation).
 *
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

void main()
{
    /* The output pixel covers vTexel +- vHalf. EDGE is the last game
     * pixel edge before its right (bottom) end: the pixel takes the
     * share of game pixel EDGE that it covers, the rest from EDGE - 1.
     * Without an edge inside it the share is 1 and the sample lands on
     * the centre of its own game pixel. */
    vec2 edge = floor(vTexel + vHalf);
    vec2 share = clamp((vTexel + vHalf - edge) / (2.0 * vHalf), 0.0, 1.0);

    FragColor = vec4(COMPAT_TEXTURE(Texture,
                     (edge - 0.5 + share) * (1.0 / TextureSize)).rgb, 1.0);
}

#endif
