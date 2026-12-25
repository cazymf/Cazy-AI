// CAZY AI • Film Leak
// A moving slit, its diffuse reflection and a soft, off-axis pool of light.
float falloff(float x) { return exp(-x*x); }

vec4 transition(vec2 p)
{
    if (progress <= 0.0) return getFromColor(p);
    if (progress >= 1.0) return getToColor(p);

    float t = progress;
    vec2 metric = vec2(ratio, 1.0) / max(ratio, 1.0);
    vec2 q = (p - 0.5) * metric;
    float gate = smoothstep(0.0, 0.28, t) * (1.0 - smoothstep(0.68, 1.0, t));
    float sweep = mix(-0.91, 0.91, t);
    float bend = 0.14 * q.y + 0.084 * sin(4.3 * q.y + 2.7*t) - 0.06;
    float d = q.x - sweep + bend;
    float warm = falloff((d + 0.063) / 0.213) * falloff((q.y - 0.23) / 0.56);
    float slit = falloff(d / 0.034) * falloff((q.y - 0.33) / 0.36);
    float veil = falloff((d - 0.08) / 0.32) * falloff((q.y + 0.38) / 0.35);
    float ghost = falloff((q.x + 0.68 * sweep - 0.08 * q.y) / 0.18)
                * falloff((q.y + 0.25) / 0.58);

    vec4 a = getFromColor(p);
    vec4 b = getToColor(p);
    float highlights = dot(b.rgb - a.rgb, vec3(0.2126, 0.7152, 0.0722));
    float curtain = smoothstep(-0.223, 0.223, -d + 0.055 * highlights);
    curtain *= smoothstep(0.0, 0.12, t);
    curtain = mix(curtain, 1.0, smoothstep(0.88, 1.0, t));
    vec3 film = sqrt(mix(a.rgb*a.rgb, b.rgb*b.rgb, curtain));
    vec3 spill = vec3(0.68, 0.165, 0.034) * warm + vec3(0.38, 0.25, 0.10) * slit
               + vec3(0.26, 0.035, 0.11) * veil + vec3(0.03, 0.091, 0.162) * ghost;
    // Compress the added exposure against available headroom, retaining whites.
    film += (1.0 - film) * (1.0 - exp(-gate * spill));
    return vec4(film, mix(a.a, b.a, curtain));
}
