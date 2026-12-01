#version 330

in vec2 v_UV;

layout(location = 0) out vec4 FragColor;

uniform sampler2D u_HDRScene;
uniform float u_Exposure;

void main()
{
    vec3 hdr = texture(u_HDRScene, v_UV).rgb;
    vec3 mapped = vec3(1.0) - exp(-hdr * u_Exposure);
    mapped = pow(mapped, vec3(1.0 / 2.2));

    float distanceFromCentre = length((v_UV - vec2(0.5)) * vec2(1.15, 1.0));
    float vignette = 1.0 - smoothstep(0.34, 0.78, distanceFromCentre);
    mapped *= mix(0.42, 1.0, vignette);

    FragColor = vec4(mapped, 1.0);
}
