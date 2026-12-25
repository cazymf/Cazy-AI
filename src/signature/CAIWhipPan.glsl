// CAZY AI • Whip Pan
// The shots meet at x=1 on a two-frame film strip. Reflect a narrow margin
// across that join so the shutter can integrate both sides without a seam.
vec4 filmStrip(vec2 q)
{
    if (q.x < 0.973) return getFromColor(clamp(q, 0.0, 1.0));
    if (q.x > 1.027) return getToColor(clamp(q - vec2(1.0, 0.0), 0.0, 1.0));
    float edge = abs(q.x - 1.0);
    return mix(getFromColor(vec2(1.0 - edge, q.y)), getToColor(vec2(edge, q.y)),
               smoothstep(0.973, 1.027, q.x));
}

vec4 transition(vec2 p)
{
    if (progress <= 0.0) return getFromColor(p);
    if (progress >= 1.0) return getToColor(p);

    float t = progress;
    float s = 1.0 - t;
    float sum = t*t*t + s*s*s;
    float travel = t*t*t / sum;
    // Normalized derivative of travel. Only moving frames pick up blur.
    float speed = (t*s / sum) * (t*s / sum);
    float bank = clamp(ratio, 0.5, 2.0);
    vec2 base = (p - 0.5) * (1.0 - 0.095 * speed) + 0.5;
    base.x += travel + (p.y - 0.5) * speed * 0.070 / bank;
    base.y += (p.x - 0.5) * speed * 0.014 * bank;
    vec2 shutter = vec2(0.124, 0.011 * bank) * speed;

    // Stratified shutter samples. The offset is fixed in screen space so
    // fast detail breaks up softly instead of forming multiple hard copies.
    int taps = 5 + 2 * int(20.0 * speed);
    float phase = fract(dot(gl_FragCoord.xy, vec2(0.75487767, 0.56984029)));
    vec4 total = vec4(0.0);
    float weight = 0.0;
    for (int i = 0; i < taps; ++i) {
        float u = 2.0 * (float(i) + phase) / float(taps) - 1.0;
        float w = 1.0 - 0.74 * u*u;
        vec4 c = filmStrip(clamp(base + shutter * u, vec2(0.0), vec2(2.0, 1.0)));
        total += vec4(c.rgb * c.rgb, c.a) * w;
        weight += w;
    }
    total /= weight;
    return vec4(sqrt(total.rgb), total.a);
}
