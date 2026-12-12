#version 330 core
// Shared by the Earth, cloud and atmosphere passes (unit sphere scaled by uModel).
layout(location = 0) in vec3 aPos;   // unit sphere, Earth-fixed
layout(location = 1) in vec2 aUV;

uniform mat4 uModel;      // ECI <- Earth-fixed rotation (ERA) times radius
uniform mat4 uViewProj;

out vec3 vObjPos;
out vec3 vWorldPos;
out vec2 vUV;

void main()
{
    vec4 world = uModel * vec4(aPos, 1.0);
    vObjPos = aPos;
    vWorldPos = world.xyz;
    vUV = aUV;
    gl_Position = uViewProj * world;
}
