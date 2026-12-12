#version 330 core
// Glow shell (radius uRadius, in Earth radii) around the limb, additive.
// Brightness depends on how close the view ray passes to the Earth's centre:
// strongest at the limb, fading to 0 at the top of the shell and toward the
// middle of the disk. Brighter on the sunlit side.
in vec3 vObjPos;
in vec3 vWorldPos;
in vec2 vUV;

uniform mat3 uRot;
uniform vec3 uSunDir;
uniform vec3 uCamPos;
uniform float uRadius;

out vec4 fragColor;

void main()
{
    vec3 D = normalize(vWorldPos - uCamPos);               // view ray
    float h = length(vWorldPos - D * dot(vWorldPos, D));   // ray's closest distance to centre
    float glow;
    if (h >= 1.0) {
        float t = clamp((h - 1.0) / (uRadius - 1.0), 0.0, 1.0);
        glow = (1.0 - t) * (1.0 - t);
    } else {
        glow = pow(h, 16.0);
    }
    vec3 N = normalize(uRot * normalize(vObjPos));
    float sun = smoothstep(-0.3, 0.3, dot(N, uSunDir));
    fragColor = vec4(vec3(0.30, 0.55, 1.0) * glow * sun * 0.9, 0.0);
}
