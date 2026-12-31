#version 440

layout(location = 0) in vec2 v_coord;
layout(location = 1) in vec2 v_spot;

layout(location = 0) out vec4 color;

layout(std140, binding = 0) uniform Frame {
    mat4 clip;
    vec2 scale;
    float mode;
    float mirror;
    float turns;
    vec2 picture;
    float radius;
    float bt709;
    float full_range;
};

layout(binding = 1) uniform sampler2D plane_y;
layout(binding = 2) uniform sampler2D plane_u;
layout(binding = 3) uniform sampler2D plane_v;

// How much of the pixel is inside the picture's rounded corners, premultiplied into the color.
vec4 rounded(vec3 rgb)
{
    if (radius < 0.5) {
        return vec4(rgb, 1.0);
    }

    vec2 corner = abs(v_spot - picture * 0.5) - (picture * 0.5 - radius);
    float distance = length(max(corner, 0.0)) + min(max(corner.x, corner.y), 0.0) - radius;
    float alpha = clamp(0.5 - distance, 0.0, 1.0);

    return vec4(rgb * alpha, alpha);
}

void main()
{
    // Mode 2: RGBA in the first plane.
    if (mode > 1.5 && mode < 2.5) {
        color = rounded(texture(plane_y, v_coord).rgb);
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

    // BT.601 or BT.709, for the limited range; the full range is not stretched.
    vec4 weights = bt709 > 0.5 ? vec4(1.792741, 0.213249, 0.532909, 2.112402) : vec4(1.596027, 0.391762, 0.812968, 2.017232);

    if (full_range > 0.5) {
        weights *= 224.0 / 255.0;
    } else {
        y = 1.164384 * (y - 0.0625);
    }

    float u = chroma.x - 0.5;
    float v = chroma.y - 0.5;

    vec3 rgb = vec3(y + weights.x * v, y - weights.y * u - weights.z * v, y + weights.w * u);
    color = rounded(clamp(rgb, 0.0, 1.0));
}
