#version 330 core
// Turns each trail segment into a screen-space quad uWidth pixels wide
// (core OpenGL only guarantees 1-pixel lines).
layout(lines) in;
layout(triangle_strip, max_vertices = 4) out;

uniform vec2 uViewport;   // pixels
uniform float uWidth;     // pixels

in float vAgeIn[];
out float vAge;

void main()
{
    vec4 p0 = gl_in[0].gl_Position;
    vec4 p1 = gl_in[1].gl_Position;
    if (p0.w <= 0.0 || p1.w <= 0.0) return;   // segment crosses the camera plane

    vec2 s0 = p0.xy / p0.w * uViewport * 0.5;
    vec2 s1 = p1.xy / p1.w * uViewport * 0.5;
    vec2 d = s1 - s0;
    float len = length(d);
    vec2 n = len > 1e-6 ? vec2(-d.y, d.x) / len : vec2(0.0, 1.0);
    vec2 off = n * uWidth * 0.5 / (uViewport * 0.5);   // back to NDC

    vAge = vAgeIn[0];
    gl_Position = vec4(p0.xy + off * p0.w, p0.zw); EmitVertex();
    gl_Position = vec4(p0.xy - off * p0.w, p0.zw); EmitVertex();
    vAge = vAgeIn[1];
    gl_Position = vec4(p1.xy + off * p1.w, p1.zw); EmitVertex();
    gl_Position = vec4(p1.xy - off * p1.w, p1.zw); EmitVertex();
    EndPrimitive();
}
