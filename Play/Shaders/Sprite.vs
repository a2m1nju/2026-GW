#version 330

in vec2 a_Position;
in vec2 a_UV;

out vec2 v_UV;

uniform vec2 u_Position;
uniform vec2 u_Size;
uniform vec4 u_UVRect;
uniform float u_FlipX;

void main()
{
    vec2 uv = a_UV;
    if (u_FlipX > 0.5)
        uv.x = 1.0 - uv.x;

    v_UV = mix(u_UVRect.xy, u_UVRect.zw, uv);
    gl_Position = vec4(a_Position * u_Size + u_Position, 0.0, 1.0);
}
