#version 330 core
// Sky sphere around the camera (view without translation).
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;

uniform mat4 uViewProj;

out vec2 vUV;

void main()
{
    // Seen from inside, so flip u to keep the sky's left/right orientation.
    vUV = vec2(1.0 - aUV.x, aUV.y);
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
