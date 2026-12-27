#version 450
// Made by relief/make_shaders.py.
// A painted wall whose pipes and holes have a height (relief/relief.py), and whose black parts are open.
// The line from the eye is followed from the highest the paint can stand to the deepest, in 10 steps. The highest
// place where it is below the paint is what one sees; 3 halvings then find the place within that step.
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
{
	float far = length(v_way), out_ = abs(v_eye.z), least = max(out_, far * 0.6);
	// Less and less at a flat angle, where the steps would be too far apart.
	vec2 slope = v_eye.xy * (RANGE / least);
	float hit0 = 0.0;
	float hit1 = max(hit0, step(0.90000, texture(u_relief, clamp(v_place + slope * 0.80000, v_piece.xy, v_piece.zw)).a) * 0.90000);
	float hit2 = max(hit1, step(0.80000, texture(u_relief, clamp(v_place + slope * 0.60000, v_piece.xy, v_piece.zw)).a) * 0.80000);
	float hit3 = max(hit2, step(0.70000, texture(u_relief, clamp(v_place + slope * 0.40000, v_piece.xy, v_piece.zw)).a) * 0.70000);
	float hit4 = max(hit3, step(0.60000, texture(u_relief, clamp(v_place + slope * 0.20000, v_piece.xy, v_piece.zw)).a) * 0.60000);
	float hit5 = max(hit4, step(0.50000, texture(u_relief, clamp(v_place + slope * 0.00000, v_piece.xy, v_piece.zw)).a) * 0.50000);
	float hit6 = max(hit5, step(0.40000, texture(u_relief, clamp(v_place + slope * -0.20000, v_piece.xy, v_piece.zw)).a) * 0.40000);
	float hit7 = max(hit6, step(0.30000, texture(u_relief, clamp(v_place + slope * -0.40000, v_piece.xy, v_piece.zw)).a) * 0.30000);
	float hit8 = max(hit7, step(0.20000, texture(u_relief, clamp(v_place + slope * -0.60000, v_piece.xy, v_piece.zw)).a) * 0.20000);
	float hit9 = max(hit8, step(0.10000, texture(u_relief, clamp(v_place + slope * -0.80000, v_piece.xy, v_piece.zw)).a) * 0.10000);
	float try10 = hit9 + 0.05000;
	float hit10 = max(hit9, step(try10, texture(u_relief, clamp(v_place + slope * (try10 * 2.0 - 1.0), v_piece.xy, v_piece.zw)).a) * try10);
	float try11 = hit10 + 0.02500;
	float hit11 = max(hit10, step(try11, texture(u_relief, clamp(v_place + slope * (try11 * 2.0 - 1.0), v_piece.xy, v_piece.zw)).a) * try11);
	float try12 = hit11 + 0.01250;
	float hit12 = max(hit11, step(try12, texture(u_relief, clamp(v_place + slope * (try12 * 2.0 - 1.0), v_piece.xy, v_piece.zw)).a) * try12);
	vec2 place = clamp(v_place + slope * (hit12 * 2.0 - 1.0), v_piece.xy, v_piece.zw);
	vec4 c = textureGrad(u_picture, place, dFdx(v_place), dFdy(v_place)) * v_color;
	if (c.a < 0.394)
		discard;
	vec3 n = texture(u_relief, place).rgb * 2.0 - 1.0;
	// What faces the eye is a little brighter than what is turned away. What lies flat keeps its light.
	float light = clamp(1.0 + 0.5 * (dot(n.xy, v_eye.xy) * WIDTH + (n.z - 1.0) * out_) / least, 0.5, 1.2);
	o_color = vec4(c.rgb * light, c.a);
}
