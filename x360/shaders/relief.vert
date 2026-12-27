#version 450
// A wall with a height map. Each corner says how the picture's place changes with where one is on the wall, so that a
// line from the eye can be followed through the picture.
layout(push_constant) uniform Push { mat4 clip; vec4 eye; } push;	// the eye in the wall's own space
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec4 a_color;
layout(location = 2) in vec2 a_place;
layout(location = 3) in vec4 a_piece;	// left, top, right, bottom of the piece of the picture, 31 to each 32 pixels
layout(location = 4) in vec3 a_across;
layout(location = 5) in vec3 a_down;
layout(location = 6) in vec3 a_out;
layout(location = 0) out vec4 v_color;
layout(location = 1) out vec2 v_place;
layout(location = 2) out vec4 v_piece;
layout(location = 3) out vec3 v_eye;	// towards the eye: across the picture, down it, and out of it
layout(location = 4) out vec3 v_way;

void main()
{
	vec3 eye = push.eye.xyz - a_position;
	gl_Position = push.clip * vec4(a_position, 1.0);
	v_color = a_color.zyxw;
	v_place = a_place;
	v_piece = a_piece.wzyx * (255.0 / 248.0) + vec4(0.002, 0.002, -0.002, -0.002);
	v_way = eye;
	v_eye = vec3(dot(a_across, eye), dot(a_down, eye), dot(a_out, eye));
}
