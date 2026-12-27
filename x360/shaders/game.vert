#version 450
// The game lights its own vertices, so this only moves them.
layout(push_constant) uniform Push { mat4 clip; } push;
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec4 a_color;	// blue, green, red, alpha, as the bytes of 0xAARRGGBB come in
layout(location = 2) in vec2 a_place;
layout(location = 0) out vec4 v_color;
layout(location = 1) out vec2 v_place;

void main()
{
	gl_Position = push.clip * vec4(a_position, 1.0);
	v_color = a_color.zyxw;
	v_place = a_place;
}
