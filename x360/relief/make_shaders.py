#!/usr/bin/env python3
"""Writes shaders/relief.frag and relief_cutout.frag: the steps are written out, as each is one read and no jump.

Every value has a name of its own: xsdk's compiler does not follow one that changes in a shader with discard."""
from pathlib import Path

STEPS = 10
HALVINGS = 3
OUT = Path(__file__).resolve().parent.parent / 'shaders'


def height(at):
    return f'texture(u_relief, clamp(v_place + slope * {at}, v_piece.xy, v_piece.zw)).a'


def shader(cutout):
    s = f'''#version 450
// Made by relief/make_shaders.py.
// A painted wall whose pipes and holes have a height (relief/relief.py){', and whose black parts are open' if cutout else ''}.
// The line from the eye is followed from the highest the paint can stand to the deepest, in {STEPS} steps. The highest
// place where it is below the paint is what one sees; {HALVINGS} halvings then find the place within that step.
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

void main()
{{
	float far = length(v_way), out_ = abs(v_eye.z), least = max(out_, far * 0.6);
	// Less and less at a flat angle, where the steps would be too far apart.
	vec2 slope = v_eye.xy * (RANGE / least);
	float hit0 = 0.0;
'''
    for i in range(1, STEPS):
        a = 1 - i / STEPS
        s += f'''	float hit{i} = max(hit{i - 1}, step({a:.5f}, {height(f'{2 * a - 1:.5f}')}) * {a:.5f});
'''
    for i in range(STEPS, STEPS + HALVINGS):
        s += f'''	float try{i} = hit{i - 1} + {0.5 ** (i - STEPS + 1) / STEPS:.5f};
	float hit{i} = max(hit{i - 1}, step(try{i}, {height(f'(try{i} * 2.0 - 1.0)')}) * try{i});
'''
    s += f'''	vec2 place = clamp(v_place + slope * (hit{STEPS + HALVINGS - 1} * 2.0 - 1.0), v_piece.xy, v_piece.zw);
	vec4 c = textureGrad(u_picture, place, dFdx(v_place), dFdy(v_place)) * v_color;
'''
    if cutout:
        s += '	if (c.a < 0.394)\n		discard;\n'
    return s + '''	vec3 n = texture(u_relief, place).rgb * 2.0 - 1.0;
	// What faces the eye is a little brighter than what is turned away. What lies flat keeps its light.
	float light = clamp(1.0 + 0.5 * (dot(n.xy, v_eye.xy) * WIDTH + (n.z - 1.0) * out_) / least, 0.5, 1.2);
	o_color = vec4(c.rgb * light, c.a);
}
'''


for name, cutout in (('relief', False), ('relief_cutout', True)):
    (OUT / (name + '.frag')).write_text(shader(cutout))
