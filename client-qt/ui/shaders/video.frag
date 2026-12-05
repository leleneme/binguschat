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
    if (mode > 1.5 && mode < 2.5) {
        color = vec4(texture(plane_y, v_coord).rgb, 1.0);
        return;
    }

    float y;
    vec2 chroma;

    // Modes 3 and 4 are packed YUYV and UYVY, read twice: as two channels a pixel for the luma, and
    // as four channels per two pixels for the chroma.
    if (mode > 3.5) {
        y = texture(plane_y, v_coord).g;
        chroma = texture(plane_u, v_coord).rb;
    } else if (mode > 2.5) {
        y = texture(plane_y, v_coord).r;
        chroma = texture(plane_u, v_coord).ga;
    } else if (mode > 0.5) {
        // NV12: chroma interleaved in the second plane.
        y = texture(plane_y, v_coord).r;
        chroma = texture(plane_u, v_coord).rg;
    } else {
        y = texture(plane_y, v_coord).r;
        chroma = vec2(texture(plane_u, v_coord).r, texture(plane_v, v_coord).r);
    }

    // BT.601, limited range.
    y = 1.164384 * (y - 0.0625);
    float u = chroma.x - 0.5;
    float v = chroma.y - 0.5;

    vec3 rgb = vec3(y + 1.596027 * v, y - 0.391762 * u - 0.812968 * v, y + 2.017232 * u);
    color = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
