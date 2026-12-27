#version 450
layout(set = 0, binding = 0) uniform sampler2D u_picture;
layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_place;
layout(location = 0) out vec4 o_color;

void main()
{
	o_color = texture(u_picture, v_place) * v_color;
}
