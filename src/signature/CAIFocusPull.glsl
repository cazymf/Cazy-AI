// CAZY AI • Focus Pull
// Simulate a short focus throw with a round aperture, a weighted rim and
// restrained lens breathing. Keep the same sample pattern throughout.
vec4 transition(vec2 p)
{
    if (progress <= 0.0) return getFromColor(p);
    if (progress >= 1.0) return getToColor(p);

    float t = progress;
    float offFocus = smoothstep(0.0, 0.465, t) * (1.0 - smoothstep(0.535, 1.0, t));
    float handoff = smoothstep(0.345, 0.655, t);
    vec2 aperture = vec2(min(1.0, 1.0 / ratio), min(1.0, ratio)) * 0.039 * offFocus;
    vec2 base = (p - 0.5) / (1.0 + 0.047 * offFocus) + 0.5;
    vec2 ray = vec2(1.0, 0.0);
    mat2 stepAngle = mat2(-0.73736888, 0.67549029, -0.67549029, -0.73736888);
    vec4 sum = vec4(0.0);
    float norm = 0.0;
    for (int i = 0; i < 61; ++i) {
        float radius2 = (float(i) + 0.5) / 61.0;
        vec2 q = base + aperture * ray * sqrt(radius2);
        q = 1.0 - abs(mod(q, 2.0) - 1.0);
        vec4 sampleA = handoff < 1.0 ? getFromColor(q) : getToColor(q);
        vec4 sampleB = handoff > 0.0 ? getToColor(q) : sampleA;
        vec3 power = mix(sampleA.rgb * sampleA.rgb, sampleB.rgb * sampleB.rgb, handoff);
        float bright = smoothstep(0.39, 0.92, dot(power, vec3(0.2126, 0.7152, 0.0722)));
        float weight = 1.0 + 0.43 * radius2 * radius2 + 1.45 * bright * offFocus;
        sum += vec4(power, mix(sampleA.a, sampleB.a, handoff)) * weight;
        norm += weight;
        ray = stepAngle * ray;
    }
    sum /= norm;
    return vec4(sqrt(sum.rgb), sum.a);
}
