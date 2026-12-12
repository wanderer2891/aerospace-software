#version 330 core
// Flat colour (CubeSat marker), with a little shading so it reads as a ball.
in vec3 vObjPos;
in vec3 vWorldPos;
in vec2 vUV;

uniform vec4 uColor;
uniform vec3 uCamPos;

out vec4 fragColor;

void main()
{
    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 N = normalize(vObjPos);   // marker is only translated and scaled
    fragColor = vec4(uColor.rgb * (0.55 + 0.45 * max(dot(N, V), 0.0)), uColor.a);
}
