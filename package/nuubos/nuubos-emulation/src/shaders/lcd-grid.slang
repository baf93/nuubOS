#version 450
/*
 * nuubOS LCD grid (GPL-3.0-or-later, LICENSING.md): the Vulkan (slang)
 * form of lcd-grid.glsl, the same maths; see there.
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

/* How dark the grid is: 0 none, 1 black. */
#define GRID_STRENGTH 0.25

#pragma stage vertex
layout(location = 0) in vec4 Position;
layout(location = 1) in vec2 TexCoord;
layout(location = 0) out vec2 vTexel;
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
    vec3 colour = texture(Source, (edge - 0.5 + share) * params.SourceSize.zw).rgb;
    vec2 start = vTexel - vHalf;
    vec2 next = ceil(start);
    vec2 line = clamp((min(vTexel + vHalf, next) - max(start, next - 2.0 * vHalf)) / (2.0 * vHalf), 0.0, 1.0);
    FragColor = vec4(colour * (1.0 - GRID_STRENGTH * max(line.x, line.y)), 1.0);
}
