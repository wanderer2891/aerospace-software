#version 330 core
in float vAge;

uniform vec4 uColor;

out vec4 fragColor;

void main()
{
    fragColor = vec4(uColor.rgb, uColor.a * mix(0.15, 1.0, vAge));
}
