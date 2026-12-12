#version 330 core
in vec2 vUV;

uniform sampler2D uStars;
uniform float uBrightness;

out vec4 fragColor;

void main()
{
    fragColor = vec4(texture(uStars, vUV).rgb * uBrightness, 1.0);
}
