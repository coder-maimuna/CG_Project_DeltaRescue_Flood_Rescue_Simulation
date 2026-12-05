
#version 330 core

// Main scene shader:
//   sun + sky lighting, soft shadow mapping, procedural surface detail,
//   animated water, and distance fog that blends into the sky shader.

in vec3 WorldPosition;
in vec3 LocalPosition;
in vec3 Normal;
in vec4 LightSpacePosition;

out vec4 FragColor;

uniform vec3  objectColor;
uniform float time;
uniform int   material;      // see the MAT_* constants below
uniform vec4  waterInfo;     // x,y = centre (x,z), z = half-width / radius
uniform float waterKind;     // 0 = flowing river, 1 = still pond

uniform vec3  cameraPos;
uniform vec3  lightDir;      // direction TOWARDS the sun
uniform sampler2D shadowMap;
uniform int   useShadows;

// Must match HORIZON / ZENITH in sky.frag so fog melts into the sky.
const vec3 HORIZON = vec3(0.50, 0.66, 0.88);
const vec3 ZENITH  = vec3(0.07, 0.22, 0.62);

const int MAT_FLAT   = 0;
const int MAT_WATER  = 1;
const int MAT_GROUND = 2;
const int MAT_CROP   = 3;
const int MAT_DIRT   = 4;
const int MAT_TIN    = 5;
const int MAT_GLASS  = 6;
const int MAT_MUD    = 7;
const int MAT_WOOD   = 8;
const int MAT_LEAF   = 9;
const int MAT_FABRIC = 10;
const int MAT_PLASTER = 11;

// ---------------------------------------------------------------- noise
float hash21(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float hash31(vec3 p)
{
    p = fract(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}

float vnoise3(vec3 p)
{
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);

    return mix(
        mix(mix(hash31(i),                  hash31(i + vec3(1,0,0)), f.x),
            mix(hash31(i + vec3(0,1,0)),    hash31(i + vec3(1,1,0)), f.x), f.y),
        mix(mix(hash31(i + vec3(0,0,1)),    hash31(i + vec3(1,0,1)), f.x),
            mix(hash31(i + vec3(0,1,1)),    hash31(i + vec3(1,1,1)), f.x), f.y),
        f.z);
}

float fbm3(vec3 p)
{
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; i++)
    {
        v += a * vnoise3(p);
        p = p * 2.03 + 17.1;
        a *= 0.5;
    }
    return v;
}

// ---------------------------------------------------------------- tone map
vec3 aces(vec3 x)
{
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14),
                 0.0, 1.0);
}

// Cheap analytic sky used for water / glass reflections
vec3 skyColor(vec3 dir, vec3 L)
{
    float h  = max(dir.y, 0.0);
    vec3 sky = mix(HORIZON, ZENITH, pow(h, 0.55));
    float sd = max(dot(dir, L), 0.0);
    sky += vec3(1.0, 0.80, 0.50) * pow(sd, 8.0) * 0.20;
    return sky;
}

// ---------------------------------------------------------------- shadows
float shadowFactor(float ndl)
{
    vec3 p = LightSpacePosition.xyz / LightSpacePosition.w;
    p = p * 0.5 + 0.5;

    if (p.z > 1.0) return 1.0;

    float bias = max(0.0014 * (1.0 - ndl), 0.0004);
    vec2  texel = 1.0 / vec2(textureSize(shadowMap, 0));

    // 5x5 PCF with a tent weight -> soft, stable edges
    float sum = 0.0;
    float wsum = 0.0;
    for (int x = -2; x <= 2; x++)
    {
        for (int y = -2; y <= 2; y++)
        {
            float w = (3.0 - abs(float(x))) * (3.0 - abs(float(y)));
            float closest = texture(shadowMap, p.xy + vec2(x, y) * texel * 1.2).r;
            sum  += w * ((p.z - bias) > closest ? 0.0 : 1.0);
            wsum += w;
        }
    }

    float s = sum / wsum;

    // Fade out at the edge of the shadow map
    float edge = smoothstep(0.0, 0.05,
                 min(min(p.x, 1.0 - p.x), min(p.y, 1.0 - p.y)));

    return mix(1.0, s, edge);
}

// ---------------------------------------------------------------- water waves
// Gradient of a sum of directional sine waves
vec2 waveGradient(vec2 q, float t)
{
    vec2 g = vec2(0.0);

    g += normalize(vec2( 1.0, 0.35)) * cos(dot(normalize(vec2( 1.0, 0.35)), q) * 2.6 + t * 1.3) * 0.060 * 2.6;
    g += normalize(vec2(-0.4, 1.00)) * cos(dot(normalize(vec2(-0.4, 1.00)), q) * 4.1 + t * 1.9) * 0.045 * 4.1;
    g += normalize(vec2( 0.8,-0.60)) * cos(dot(normalize(vec2( 0.8,-0.60)), q) * 7.3 + t * 2.7) * 0.030 * 7.3;
    g += normalize(vec2(-1.0,-0.20)) * cos(dot(normalize(vec2(-1.0,-0.20)), q) * 13.0 + t * 3.6) * 0.016 * 13.0;

    return g;
}

void main()
{
    vec3 N = normalize(Normal);

    vec3  toCam = cameraPos - WorldPosition;
    float dist  = length(toCam);
    vec3  V     = toCam / dist;

    // Double-sided: always light the side that faces the viewer
    if (dot(N, V) < 0.0) N = -N;

    vec3  L   = normalize(lightDir);
    float ndl = max(dot(N, L), 0.0);

    float sh = 1.0;
    if (useShadows == 1) sh = shadowFactor(ndl);

    vec3  albedo   = pow(objectColor, vec3(2.2));
    float specAmt  = 0.0;
    float shininess = 32.0;
    float translucency = 0.0;
    vec3  emissive = vec3(0.0);
    float alpha    = 1.0;

    vec3 wp = WorldPosition;

    // ------------------------------------------------------------ materials
    if (material == MAT_FLAT)
    {
        albedo *= 0.93 + 0.14 * vnoise3(wp * 9.0);
    }
    else if (material == MAT_GROUND)
    {
        if (N.y > 0.5)
        {
            float patches = fbm3(vec3(wp.xz * 0.35, 1.0));
            float blades  = vnoise3(vec3(wp.xz * 7.0, 3.0));
            float fine    = vnoise3(vec3(wp.xz * 26.0, 7.0));

            vec3 dry   = albedo * vec3(1.35, 1.20, 0.55);
            vec3 lush  = albedo * vec3(0.80, 0.95, 0.80);
            vec3 grass = mix(lush, dry, smoothstep(0.35, 0.70, patches));

            grass *= 0.80 + 0.22 * blades + 0.14 * fine;
            albedo = grass;
        }
        else
        {
            // Cut sides of the terrain slab: exposed soil
            albedo = vec3(0.12, 0.075, 0.04) * (0.8 + 0.4 * vnoise3(wp * 6.0));
        }
    }
    else if (material == MAT_CROP)
    {
        // Rice seedlings planted on a regular grid in muddy paddy water
        vec2  q  = wp.xz * 3.4;
        vec2  id = floor(q);
        vec2  f  = fract(q) - 0.5;
        float h  = hash21(id);

        float clump = smoothstep(0.50, 0.12, length(f + (vec2(h, fract(h * 7.3)) - 0.5) * 0.12));
        float aa    = smoothstep(0.30, 0.90, fwidth(q.x) * 3.0);   // fade to average colour far away
        clump = mix(clump, 0.80, aa);

        vec3 crop = albedo * mix(vec3(0.65, 0.95, 0.55), vec3(1.30, 1.25, 0.70), h);
        vec3 soil = vec3(0.05, 0.05, 0.03);

        albedo = mix(soil, crop, clump);
        albedo *= 0.88 + 0.24 * fbm3(vec3(wp.xz * 0.8, 2.0));
        specAmt = (1.0 - clump) * 0.18;   // wet paddy
        shininess = 48.0;
    }
    else if (material == MAT_DIRT)
    {
        float n  = fbm3(vec3(wp.xz * 5.0, 4.0));
        float pb = smoothstep(0.80, 0.92, vnoise3(vec3(wp.xz * 22.0, 5.0)));
        albedo *= 0.75 + 0.5 * n;
        albedo = mix(albedo, albedo * 1.5, pb * 0.5);
    }
    else if (material == MAT_TIN)
    {
        // Corrugated iron: ribs run down the roof slope (local x)
        float rib = sin(LocalPosition.x * 34.0);
        albedo *= 0.80 + 0.20 * rib;
        float rust = fbm3(wp * 2.2);
        albedo = mix(albedo, albedo * vec3(1.4, 0.8, 0.5), smoothstep(0.50, 0.75, rust) * 0.6);
        specAmt = 0.12;
        shininess = 40.0;
    }
    else if (material == MAT_GLASS)
    {
        vec3 R = reflect(-V, N);
        float fres = 0.10 + 0.90 * pow(1.0 - max(dot(N, V), 0.0), 4.0);
        albedo = vec3(0.01, 0.025, 0.04);
        emissive = skyColor(R, L) * fres * 0.9;
        specAmt = 1.0;
        shininess = 120.0;
    }
    else if (material == MAT_MUD)
    {
        float streak = fbm3(wp * vec3(6.0, 2.0, 6.0));
        albedo *= 0.78 + 0.34 * streak;
        // damp, darker base of the wall
        albedo *= mix(0.65, 1.0, smoothstep(0.0, 0.5, wp.y));
    }
    else if (material == MAT_WOOD)
    {
        float grain = vnoise3(wp * vec3(4.0, 38.0, 4.0)) * 0.5 + vnoise3(wp * vec3(38.0, 4.0, 4.0)) * 0.5;
        albedo *= 0.72 + 0.50 * grain;
    }
    else if (material == MAT_LEAF)
    {
        float n = fbm3(wp * 2.6);
        albedo *= 0.62 + 0.85 * n;

        // Volume: sunlit top, shaded underside of every leaf clump
        albedo *= mix(0.55, 1.20, clamp(N.y * 0.5 + 0.5, 0.0, 1.0));
        albedo *= vec3(1.0, 1.0, 1.0) + vec3(0.25, 0.20, -0.1) * smoothstep(0.55, 0.9, vnoise3(wp * 5.0));
        translucency = 0.45;
    }
    else if (material == MAT_PLASTER)
    {
        // Painted cement plaster: soft mottling, damp stains near the ground
        float mott = fbm3(wp * vec3(3.0, 1.5, 3.0));
        albedo *= 0.88 + 0.22 * mott;
        albedo *= mix(0.72, 1.0, smoothstep(0.0, 0.9, wp.y));
        albedo *= 1.0 - 0.18 * smoothstep(0.55, 0.85, vnoise3(wp * vec3(2.0, 0.6, 2.0) + 9.0));
    }
    else if (material == MAT_FABRIC)
    {
        float weave = 0.9 + 0.1 * sin(wp.x * 90.0) * sin(wp.y * 90.0 + wp.z * 90.0);
        albedo *= weave;
        translucency = 0.35;
    }

    // ------------------------------------------------------------ lighting
    vec3 sunCol = vec3(1.00, 0.90, 0.74) * 2.3;

    // Sky / ground hemisphere ambient
    vec3 ambSky = vec3(0.40, 0.54, 0.86) * 0.62;
    vec3 ambGnd = vec3(0.28, 0.27, 0.16) * 0.45;
    vec3 ambient = mix(ambGnd, ambSky, N.y * 0.5 + 0.5);

    vec3 col;

    if (material == MAT_WATER)
    {
        vec2 p = wp.xz;
        bool river = (waterKind < 0.5);

        // River drifts downstream (+z); ponds barely move
        vec2 q = river ? p - vec2(0.0, time * 0.55) : p + vec2(time * 0.05, time * 0.03);

        vec2 g = waveGradient(q, time);
        vec3 Nw = normalize(vec3(-g.x, 1.0, -g.y));

        // 0 at the shore -> 1 in the middle
        float d = river
            ? 1.0 - clamp(abs(p.x - waterInfo.x) / waterInfo.z, 0.0, 1.0)
            : 1.0 - clamp(length(p - waterInfo.xy) / waterInfo.z, 0.0, 1.0);

        vec3 deepC    = pow(objectColor, vec3(2.2)) * 0.65;
        vec3 shallowC = vec3(0.10, 0.20, 0.13);
        vec3 body     = mix(shallowC, deepC, smoothstep(0.0, 0.55, d));

        vec3  R    = reflect(-V, Nw);
        R.y        = abs(R.y);
        vec3  skyR = skyColor(R, L);

        float fres = 0.03 + 0.97 * pow(1.0 - max(dot(Nw, V), 0.0), 5.0);
        fres = clamp(fres, 0.04, 0.80);

        float sunSpec = pow(max(dot(R, L), 0.0), 220.0) * 7.0
                      + pow(max(dot(R, L), 0.0), 24.0)  * 0.12;

        vec3 lit = body * (ambSky * 0.9 + sunCol * 0.30 * sh);

        col = mix(lit, skyR, fres) + vec3(1.0, 0.90, 0.70) * sunSpec * sh;

        // Foam / ripples hugging the shore
        float fn   = vnoise3(vec3(q * 8.0, time * 0.4));
        float foam = smoothstep(0.20, 0.0, d) * smoothstep(0.35, 0.75, fn);
        col = mix(col, vec3(0.80, 0.84, 0.80) * (ambSky * 0.9 + 0.3), foam * 0.65);

        alpha = mix(0.66, 0.96, smoothstep(0.0, 0.45, d));
        alpha = max(alpha, foam * 0.8);
    }
    else
    {
        col = albedo * (sunCol * ndl * sh + ambient);

        // Blinn-Phong highlight
        vec3 H = normalize(L + V);
        col += vec3(1.0, 0.92, 0.80) * pow(max(dot(N, H), 0.0), shininess)
             * specAmt * sh * ndl * 3.0;

        // Light shining through leaves / cloth
        float back = pow(max(dot(-L, V), 0.0), 3.0);
        col += albedo * sunCol * translucency * back * sh * 0.6;

        col += emissive;
    }

    // ------------------------------------------------------------ fog + tone
    float fog = 1.0 - exp(-pow(dist * 0.0068, 2.0));
    col = mix(col, HORIZON, clamp(fog, 0.0, 1.0));

    col = aces(col);
    col = pow(col, vec3(1.0 / 2.2));

    FragColor = vec4(col, alpha);
}
