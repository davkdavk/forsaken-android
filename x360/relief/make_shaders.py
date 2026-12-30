#!/usr/bin/env python3
"""Writes shaders/relief.frag and relief_cutout.frag: the steps are written out, as each is one read and no jump.
Every read counts: with 15 a pixel, as it had at first, a real console was too slow.

Every value has a name of its own: xsdk's compiler does not follow one that changes in a shader with discard."""
from pathlib import Path

STEPS = 6
OUT = Path(__file__).resolve().parent.parent / 'shaders'


def height(at):
    return f'texture(u_relief, clamp(v_place + slope * {at}, v_piece.xy, v_piece.zw)).a'


def shader(cutout):
    s = f'''#version 450
// Made by relief/make_shaders.py.
// A painted wall whose pipes and holes have a height (relief/relief.py){', and whose black parts are open' if cutout else ''}.
// The line from the eye is followed from the highest the paint can stand to the deepest, in {STEPS} steps. Where it first is
// below the paint, a straight line between that step and the one before says about where it went in.
layout(set = 0, binding = 0) uniform sampler2D u_picture;
layout(set = 0, binding = 1) uniform sampler2D u_relief;	// slope in red and green, height in alpha
layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_place;
layout(location = 2) in vec4 v_piece;
layout(location = 3) in vec3 v_eye;	// towards the eye: across the picture and down it, in pictures, and out of it
layout(location = 4) in vec3 v_way;	// the same as the level has it
layout(location = 0) out vec4 o_color;

// In the level's own measure, as pieces side by side may be stretched differently. Most pictures are 1180 across.
const float WIDTH = 1180.0, RANGE = WIDTH * 8.0 / 256.0;	// the highest and the deepest
const float FADE = 2600.0, GONE = 4600.0;	// from how far on it gets flat; render_xenos.c has the last one too

void main()
{{
	float far = length(v_way), out_ = abs(v_eye.z), least = max(out_, far * 0.6);
	float much = clamp((GONE - far) * (1.0 / (GONE - FADE)), 0.0, 1.0);
	// Less and less at a flat angle, where the steps would be too far apart.
	vec2 slope = v_eye.xy * (RANGE * much / least);
'''
    # how far the line is above the paint, at each step but the first and the last, which are sure to be above and below
    for i in range(1, STEPS):
        a = 1 - i / STEPS
        s += f'	float over{i} = {a:.5f} - {height(f"{2 * a - 1:.5f}")};\n'
    s += f'	float over0 = over1 + {1 / STEPS:.5f}, over{STEPS} = over{STEPS - 1} - {1 / STEPS:.5f};\n'
    for i in range(1, STEPS + 1):
        s += f'	float in{i} = {1 - (i - 1) / STEPS:.5f} - {1 / STEPS:.5f} * clamp(over{i - 1} / max(over{i - 1} - over{i}, 0.0001), 0.0, 1.0);\n'
    s += f'	float at{STEPS} = in{STEPS};\n'
    for i in range(STEPS - 1, 0, -1):
        s += f'	float at{i} = mix(at{i + 1}, in{i}, step(over{i}, 0.0));\n'
    s += f'''	vec2 place = clamp(v_place + slope * (at1 * 2.0 - 1.0), v_piece.xy, v_piece.zw);
	vec4 c = textureGrad(u_picture, place, dFdx(v_place), dFdy(v_place)) * v_color;
'''
    if cutout:
        s += '	if (c.a < 0.394)\n		discard;\n'
    return s + '''	vec3 n = texture(u_relief, place).rgb * 2.0 - 1.0;
	// What faces the eye is a little brighter than what is turned away. What lies flat keeps its light.
	float light = clamp(1.0 + 0.5 * much * (dot(n.xy, v_eye.xy) * WIDTH + (n.z - 1.0) * out_) / least, 0.5, 1.2);
	o_color = vec4(c.rgb * light, c.a);
}
'''


for name, cutout in (('relief', False), ('relief_cutout', True)):
    (OUT / (name + '.frag')).write_text(shader(cutout))
