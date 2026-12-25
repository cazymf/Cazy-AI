// CAZY AI • Punch Zoom
// A rapid lens push, a recoil, then a smaller return.
vec4 transition(vec2 p)
{
    if (progress <= 0.0) return getFromColor(p);
    if (progress >= 1.0) return getToColor(p);

    float t = progress;
    float attack = smoothstep(0.035, 0.535, t);
    float strike = attack*attack*attack * (1.0 - smoothstep(0.47, 0.725, t));
    float rebound = smoothstep(0.655, 0.79, t) * (1.0 - smoothstep(0.79, 1.0, t));
    float zoom = 0.67 * strike + 0.077 * rebound;
    float exposure = smoothstep(0.18, 0.45, t) * (1.0 - smoothstep(0.51, 0.71, t));
    vec2 metric = vec2(ratio, 1.0);
    vec2 origin = vec2(0.5, 0.525);
    vec2 offset = (p - origin) * metric;
    float radius = length(offset) / length(metric);
    // The second shot catches the center before it reaches the outer frame.
    float cut = smoothstep(0.385, 0.495, t - 0.20 * radius);
    float roll = (0.038 * strike - 0.009 * rebound) * min(ratio, 1.0 / ratio);
    offset = mat2(cos(roll), sin(roll), -sin(roll), cos(roll)) * offset / metric;

    int taps = 3 + 2 * int(15.0 * exposure);
    vec4 sum = vec4(0.0);
    float norm = 0.0;
    for (int i = 0; i < taps; ++i) {
        float u = (float(i) + 0.5) / float(taps) - 0.5;
        float magnification = 1.0 + zoom * (1.0 + 0.86 * exposure * u);
        vec2 q = clamp(origin + offset / magnification, 0.0, 1.0);
        vec4 c = cut < 1.0 ? getFromColor(q) : getToColor(q);
        if (cut > 0.0 && cut < 1.0) c = mix(c, getToColor(q), cut);
        float w = 1.0 - 2.8 * u*u;
        sum += vec4(c.rgb * c.rgb, c.a) * w;
        norm += w;
    }
    sum /= norm;
    return vec4(sqrt(sum.rgb), sum.a);
}
