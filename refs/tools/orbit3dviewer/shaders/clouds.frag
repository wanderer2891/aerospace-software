#version 330 core
// Cloud shell just above the surface, alpha from the cloud map.
in vec3 vObjPos;
in vec3 vWorldPos;
in vec2 vUV;

uniform sampler2D uClouds;
uniform mat3 uRot;
uniform vec3 uSunDir;
uniform float uOpacity;

out vec4 fragColor;

void main()
{
    float c = texture(uClouds, vUV).r;
    vec3 N = normalize(uRot * normalize(vObjPos));
    float light = smoothstep(-0.12, 0.35, dot(N, uSunDir));
    fragColor = vec4(vec3(0.02 + 0.98 * light), c * uOpacity);
}
