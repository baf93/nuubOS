#version 450
/*
 * nuubOS sharp shimmerless (GPL-3.0-or-later, LICENSING.md): the Vulkan
 * (slang) form of sharp-shimmerless.glsl, the same maths; see there.
 * filter_linear0 must be true.
 */

layout(push_constant) uniform Push
{
    vec4 SourceSize;
    vec4 OutputSize;
} params;

layout(std140, set = 0, binding = 0) uniform UBO
{
    mat4 MVP;
} global;

#pragma stage vertex
layout(location = 0) in vec4 Position;
layout(location = 1) in vec2 TexCoord;
layout(location = 0) out vec2 vTexel;
/* Half an output pixel, in game pixels. */
layout(location = 1) out vec2 vHalf;

void main()
{
    gl_Position = global.MVP * Position;
    vTexel = TexCoord * params.SourceSize.xy;
    vHalf = 0.5 * params.SourceSize.xy / params.OutputSize.xy;
}

#pragma stage fragment
layout(location = 0) in vec2 vTexel;
layout(location = 1) in vec2 vHalf;
layout(location = 0) out vec4 FragColor;
layout(set = 0, binding = 2) uniform sampler2D Source;

void main()
{
    vec2 edge = floor(vTexel + vHalf);
    vec2 share = clamp((vTexel + vHalf - edge) / (2.0 * vHalf), 0.0, 1.0);

    FragColor = vec4(texture(Source, (edge - 0.5 + share) * params.SourceSize.zw).rgb, 1.0);
}
