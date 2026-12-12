#version 330 core
// Orbit trail: ECI points, older points fade out.
layout(location = 0) in vec3 aPos;

uniform mat4 uViewProj;
uniform int uCount;

out float vAgeIn;   // 0 = oldest, 1 = newest

void main()
{
    vAgeIn = float(gl_VertexID) / float(max(uCount - 1, 1));
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
