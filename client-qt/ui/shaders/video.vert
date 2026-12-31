#version 440

layout(location = 0) in vec2 position;
layout(location = 1) in vec2 coord;

layout(location = 0) out vec2 v_coord;
layout(location = 1) out vec2 v_spot;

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

void main()
{
    // From the spot on screen to the spot in the frame: undo the mirror, then the turn.
    vec2 spot = coord - 0.5;

    if (mirror > 0.5) {
        spot.x = -spot.x;
    }

    int turn = int(turns + 0.5);

    if (turn == 1) {
        spot = vec2(spot.y, -spot.x);
    } else if (turn == 2) {
        spot = -spot;
    } else if (turn == 3) {
        spot = vec2(-spot.y, spot.x);
    }

    v_coord = spot + 0.5;
    v_spot = (position * 0.5 + 0.5) * picture;
    gl_Position = clip * vec4(position * scale, 0.0, 1.0);
}
