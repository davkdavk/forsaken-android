#version 450
// Made by relief/make_shaders.py.
// A painted wall whose pipes and holes have a height (relief/relief.py), and whose black parts are open.
// The line from the eye is followed from the highest the paint can stand to the deepest, in 6 steps. Where it first is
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
{
	float far = length(v_way), out_ = abs(v_eye.z), least = max(out_, far * 0.6);
	float much = clamp((GONE - far) * (1.0 / (GONE - FADE)), 0.0, 1.0);
	// Less and less at a flat angle, where the steps would be too far apart.
	vec2 slope = v_eye.xy * (RANGE * much / least);
	float over1 = 0.83333 - texture(u_relief, clamp(v_place + slope * 0.66667, v_piece.xy, v_piece.zw)).a;
	float over2 = 0.66667 - texture(u_relief, clamp(v_place + slope * 0.33333, v_piece.xy, v_piece.zw)).a;
	float over3 = 0.50000 - texture(u_relief, clamp(v_place + slope * 0.00000, v_piece.xy, v_piece.zw)).a;
	float over4 = 0.33333 - texture(u_relief, clamp(v_place + slope * -0.33333, v_piece.xy, v_piece.zw)).a;
	float over5 = 0.16667 - texture(u_relief, clamp(v_place + slope * -0.66667, v_piece.xy, v_piece.zw)).a;
	float over0 = over1 + 0.16667, over6 = over5 - 0.16667;
	float in1 = 1.00000 - 0.16667 * clamp(over0 / max(over0 - over1, 0.0001), 0.0, 1.0);
	float in2 = 0.83333 - 0.16667 * clamp(over1 / max(over1 - over2, 0.0001), 0.0, 1.0);
	float in3 = 0.66667 - 0.16667 * clamp(over2 / max(over2 - over3, 0.0001), 0.0, 1.0);
	float in4 = 0.50000 - 0.16667 * clamp(over3 / max(over3 - over4, 0.0001), 0.0, 1.0);
	float in5 = 0.33333 - 0.16667 * clamp(over4 / max(over4 - over5, 0.0001), 0.0, 1.0);
	float in6 = 0.16667 - 0.16667 * clamp(over5 / max(over5 - over6, 0.0001), 0.0, 1.0);
	float at6 = in6;
	float at5 = mix(at6, in5, step(over5, 0.0));
	float at4 = mix(at5, in4, step(over4, 0.0));
	float at3 = mix(at4, in3, step(over3, 0.0));
	float at2 = mix(at3, in2, step(over2, 0.0));
	float at1 = mix(at2, in1, step(over1, 0.0));
	vec2 place = clamp(v_place + slope * (at1 * 2.0 - 1.0), v_piece.xy, v_piece.zw);
	vec4 c = textureGrad(u_picture, place, dFdx(v_place), dFdy(v_place)) * v_color;
	if (c.a < 0.394)
		discard;
	vec3 n = texture(u_relief, place).rgb * 2.0 - 1.0;
	// What faces the eye is a little brighter than what is turned away. What lies flat keeps its light.
	float light = clamp(1.0 + 0.5 * much * (dot(n.xy, v_eye.xy) * WIDTH + (n.z - 1.0) * out_) / least, 0.5, 1.2);
	o_color = vec4(c.rgb * light, c.a);
}
