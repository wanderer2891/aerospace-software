#version 330 core
// Earth surface: day map lit by the Sun, city lights on the night side,
// normal-mapped relief, sun glint on water, blue haze toward the limb.
in vec3 vObjPos;
in vec3 vWorldPos;
in vec2 vUV;

uniform sampler2D uDay;
uniform sampler2D uNight;
uniform sampler2D uNormal;
uniform sampler2D uSpecular;   // white = water
uniform sampler2D uClouds;     // used to dim city lights under clouds
uniform mat3 uRot;             // ECI <- Earth-fixed rotation (no scale)
uniform vec3 uSunDir;          // unit vector to the Sun, ECI
uniform vec3 uCamPos;          // ECI, Earth radii
uniform float uBump;           // normal map strength

out vec4 fragColor;

void main()
{
    vec3 n0 = normalize(vObjPos);                  // geometric normal, Earth-fixed
    vec3 east = vec3(-n0.y, n0.x, 0.0);
    float le = length(east);
    east = le > 1e-5 ? east / le : vec3(0.0, 1.0, 0.0);
    vec3 north = cross(n0, east);

    vec3 tn = texture(uNormal, vUV).xyz * 2.0 - 1.0;   // tangent space: x east, y north
    vec3 nb = normalize(east * tn.x * uBump + north * tn.y * uBump + n0 * tn.z);

    vec3 Ng = normalize(uRot * n0);                // ECI
    vec3 N  = normalize(uRot * nb);
    vec3 L  = uSunDir;
    vec3 V  = normalize(uCamPos - vWorldPos);

    float cosSun = dot(Ng, L);
    float day = smoothstep(-0.12, 0.18, cosSun);   // soft terminator

    vec3 dayCol = texture(uDay, vUV).rgb;
    float diffuse = max(dot(N, L), 0.0);
    vec3 lit = dayCol * (0.04 + 1.05 * diffuse);

    float water = texture(uSpecular, vUV).r;
    vec3 H = normalize(L + V);
    float glint = water * pow(max(dot(Ng, H), 0.0), 60.0) * 0.6 * day;
    lit += vec3(1.0, 0.95, 0.85) * glint;

    float clouds = texture(uClouds, vUV).r;
    vec3 night = texture(uNight, vUV).rgb * (1.0 - 0.7 * clouds) * 1.4;

    vec3 col = mix(night, lit, day);

    float rim = pow(1.0 - max(dot(Ng, V), 0.0), 3.0);
    col += vec3(0.30, 0.55, 1.0) * rim * 0.35 * smoothstep(-0.25, 0.4, cosSun);

    fragColor = vec4(col, 1.0);
}
