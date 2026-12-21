#version 450
/*
 * nuubOS CRT (GPL-3.0-or-later, LICENSING.md): the Vulkan (slang) form of
 * crt.glsl, the same maths and parameters; see there for the why of
 * every number. The colour and beam maths run at mediump.
 */

layout(push_constant) uniform Push
{
    vec4 SourceSize;
    vec4 OutputSize;
    float CRT_SCANLINES;
    float CRT_BLEND;
} params;

#pragma parameter CRT_SCANLINES "Scanline strength" 0.25 0.0 1.0 0.05
#pragma parameter CRT_BLEND "Horizontal blend" 0.30 0.0 0.5 0.05

layout(std140, set = 0, binding = 0) uniform UBO
{
    mat4 MVP;
} global;

#pragma stage vertex
layout(location = 0) in vec4 Position;
layout(location = 1) in vec2 TexCoord;
layout(location = 0) out vec2 vTexel;
/* 1 / beam rows per line, output rows per beam line, its reciprocal,
 * 1 = whole scale. */
layout(location = 1) out vec4 vScale;
/* Beam centre, scanline strength, light gain. */
layout(location = 2) out vec3 vBeam;

void main()
{
    gl_Position = global.MVP * Position;
    vTexel = TexCoord * params.SourceSize.xy;
    float k = floor((params.SourceSize.y - 1.0) / 288.0) + 1.0;
    float s = params.OutputSize.y * k / params.SourceSize.y;
    float whole = abs(s - floor(s + 0.5)) < 0.01 ? 1.0 : 0.0;
    float strength = s >= 1.99 ? params.CRT_SCANLINES : 0.0;
    vScale = vec4(1.0 / k, s, 1.0 / s, whole);
    vBeam = vec3(whole > 0.5 ? 0.5 - 0.5 / s : 0.5, strength, 1.0 + 0.55 * strength);
}

#pragma stage fragment
layout(location = 0) in vec2 vTexel;
layout(location = 1) in vec4 vScale;
layout(location = 2) in vec3 vBeam;
layout(location = 0) out vec4 FragColor;
layout(set = 0, binding = 2) uniform sampler2D Source;

void main()
{
    vec2 base = floor(vTexel);
    vec2 f = vTexel - base;
    vec2 inv = params.SourceSize.zw;
    mediump float fl = fract(vTexel.y * vScale.x);
    mediump float tx = f.x - 0.5;
    float side = tx < 0.0 ? -1.0 : 1.0;
    mediump float melt = 0.5 * smoothstep(0.5 - params.CRT_BLEND, 0.5, abs(tx));
    mediump vec3 c0 = texture(Source, (base + 0.5) * inv).rgb;
    mediump vec3 c1 = texture(Source, (base + vec2(side + 0.5, 0.5)) * inv).rgb;
    mediump vec3 col = mix(c0, c1, melt);
    mediump float row = vScale.w > 0.5 ? (floor(fl * vScale.y) + 0.5) * vScale.z : fl;
    mediump float dy = row - vBeam.x;
    mediump float lum = dot(col, vec3(0.299, 0.587, 0.114));
    mediump float width = mix(0.20, 0.34, lum);
    mediump float beam = exp(-(dy * dy) / (2.0 * width * width));
    mediump float scan = 1.0 - vBeam.y * (1.0 - beam);
    col *= scan * vBeam.z;
    FragColor = vec4(min(col, vec3(1.0)), 1.0);
}
