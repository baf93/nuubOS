#version 450
/*
 * nuubOS sharp bilinear (GPL-3.0-or-later, LICENSING.md): the Vulkan
 * (slang) form of sharp-bilinear.glsl, the same maths; see there.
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
/* Per frame: integer scale, its hard-edged half width. */
layout(location = 1) out vec4 vScale;

void main()
{
    gl_Position = global.MVP * Position;
    vTexel = TexCoord * params.SourceSize.xy;
    vec2 scale = max(floor(params.OutputSize.xy / params.SourceSize.xy), vec2(1.0));
    vScale = vec4(scale, 0.5 - 0.5 / scale);
}

#pragma stage fragment
layout(location = 0) in vec2 vTexel;
layout(location = 1) in vec4 vScale;
layout(location = 0) out vec4 FragColor;
layout(set = 0, binding = 2) uniform sampler2D Source;

void main()
{
    vec2 offset = fract(vTexel) - 0.5;
    vec2 blend = (offset - clamp(offset, -vScale.zw, vScale.zw)) * vScale.xy + 0.5;
    FragColor = vec4(texture(Source, (floor(vTexel) + blend) * params.SourceSize.zw).rgb, 1.0);
}
