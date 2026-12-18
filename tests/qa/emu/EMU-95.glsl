// nuubOS QA (EMU-95): a GPU-heavy one-pass shader, N texture reads a pixel
// at viewport size, the load of a 3-pass dot-matrix shader on a 640x480 console.
#if defined(VERTEX)
attribute vec4 VertexCoord;
attribute vec4 TexCoord;
uniform mat4 MVPMatrix;
varying vec2 vTex;
void main()
{
    gl_Position = MVPMatrix * VertexCoord;
    vTex = TexCoord.xy;
}
#elif defined(FRAGMENT)
#ifdef GL_ES
precision mediump float;
#endif
uniform sampler2D Texture;
uniform vec2 TextureSize;
varying vec2 vTex;
void main()
{
    vec4 c = vec4(0.0);
    for (int i = 0; i < TAPS; i++) {
        vec2 o = vec2(float(i) * 0.37, float(i) * 0.71) / TextureSize;
        c += texture2D(Texture, vTex + o);
    }
    gl_FragColor = c / float(TAPS);
}
#endif
