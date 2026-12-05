#version 440

layout(location = 0) in vec2 v_coord;

layout(location = 0) out vec4 color;

layout(std140, binding = 0) uniform Frame {
    mat4 clip;
    vec2 scale;
    float mode;
    float mirror;
    float turns;
};

layout(binding = 1) uniform sampler2D plane_y;
layout(binding = 2) uniform sampler2D plane_u;
layout(binding = 3) uniform sampler2D plane_v;

void main()
{
    // Mode 2: RGBA in the first plane.
    if (mode > 1.5) {
        color = vec4(texture(plane_y, v_coord).rgb, 1.0);
        return;
    }

    // Mode 1 is NV12, chroma interleaved in the second plane; mode 0 is I420.
    float y = texture(plane_y, v_coord).r;
    vec2 chroma = mode > 0.5 ? texture(plane_u, v_coord).rg : vec2(texture(plane_u, v_coord).r, texture(plane_v, v_coord).r);

    // BT.601, limited range.
    y = 1.164384 * (y - 0.0625);
    float u = chroma.x - 0.5;
    float v = chroma.y - 0.5;

    vec3 rgb = vec3(y + 1.596027 * v, y - 0.391762 * u - 0.812968 * v, y + 2.017232 * u);
    color = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
