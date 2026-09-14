#version 330

in vec2 v_UV;

layout(location = 0) out vec4 FragColor;

uniform sampler2D u_Sprite;

void main()
{
    FragColor = texture(u_Sprite, v_UV);
}
