#version 330 core

// Procedural daytime sky: gradient, sun, and slowly drifting clouds.
// The horizon colour MUST match HORIZON in basic.frag so distance fog blends in.

in vec2 ndc;
out vec4 FragColor;

uniform vec3  camRight;
uniform vec3  camUp;
uniform vec3  camForward;
uniform float tanHalfFov;
uniform float aspect;
uniform float time;
uniform vec3  lightDir;     // direction TOWARDS the sun

const vec3 HORIZON = vec3(0.50, 0.66, 0.88);
const vec3 ZENITH  = vec3(0.07, 0.22, 0.62);

float hash21(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float vnoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);

    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));

    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm(vec2 p)
{
    float v = 0.0;
    float a = 0.5;

    for (int i = 0; i < 5; i++)
    {
        v += a * vnoise(p);
        p = p * 2.03 + 17.1;
        a *= 0.5;
    }

    return v;
}

vec3 aces(vec3 x)
{
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14),
                 0.0, 1.0);
}

void main()
{
    vec3 dir = normalize(
        camForward
        + ndc.x * aspect * tanHalfFov * camRight
        + ndc.y * tanHalfFov * camUp
    );

    float h = max(dir.y, 0.0);

    // Base gradient
    vec3 sky = mix(HORIZON, ZENITH, pow(h, 0.55));

    // Sun glow and disc
    float sd = max(dot(dir, normalize(lightDir)), 0.0);
    sky += vec3(1.0, 0.80, 0.50) * pow(sd, 8.0)   * 0.20;
    sky += vec3(1.0, 0.88, 0.65) * pow(sd, 160.0) * 1.10;
    sky += vec3(1.0, 0.95, 0.85) * smoothstep(0.9993, 0.9998, sd) * 6.0;

    // Clouds projected onto a plane high above the village
    if (dir.y > 0.01)
    {
        vec2 p = dir.xz / (dir.y + 0.12);
        vec2 wind = vec2(time * 0.018, time * 0.006);

        float d  = fbm(p * 0.30 + wind);
        float cl = smoothstep(0.50, 0.80, d);

        // Fake self-shadowing: sample towards the sun
        vec2 toSun = normalize(lightDir.xz + vec2(0.001));
        float d2 = fbm((p + toSun * 0.35) * 0.30 + wind);
        float lit = clamp(1.0 - (d2 - d) * 3.5, 0.0, 1.0);

        vec3 cloudShade = vec3(0.55, 0.62, 0.76);
        vec3 cloudLit   = vec3(1.25, 1.20, 1.12);
        vec3 cloudCol   = mix(cloudShade, cloudLit, lit);

        float fade = smoothstep(0.01, 0.20, dir.y);
        sky = mix(sky, cloudCol, cl * fade * 0.95);
    }

    vec3 col = aces(sky);
    col = pow(col, vec3(1.0 / 2.2));

    FragColor = vec4(col, 1.0);
}
