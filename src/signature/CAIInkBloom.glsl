// CAZY AI • Ink Bloom
// The paper texture stays anchored to the frame. Only the fluid front moves.
float grain(vec2 cell)
{
    vec2 v = fract(cell * vec2(0.13971, 0.11787));
    v += dot(v, v.yx + 23.91);
    return fract((v.x + v.y) * v.x);
}

float paper(vec2 q)
{
    vec2 cell = floor(q);
    vec2 f = fract(q);
    f = f*f*(3.0 - 2.0*f);
    return mix(mix(grain(cell), grain(cell + vec2(1, 0)), f.x),
               mix(grain(cell + vec2(0, 1)), grain(cell + vec2(1, 1)), f.x), f.y);
}

vec4 transition(vec2 p)
{
    if (progress <= 0.0) return getFromColor(p);
    if (progress >= 1.0) return getToColor(p);

    vec2 metric = vec2(ratio, 1.0) / max(ratio, 1.0);
    vec2 q = (p - vec2(0.395, 0.458)) * metric;
    vec2 fiber = mat2(0.82, -0.57, 0.57, 0.82) * q;
    float arrival = length(fiber * vec2(0.82, 1.08));
    arrival = min(arrival, 0.14 + length(q - vec2(0.24, 0.07) * metric));
    arrival = min(arrival, 0.24 + length(q - vec2(-0.16, -0.23) * metric));
    vec2 flow = fiber * vec2(5.3, 8.1) + vec2(8.7, 2.6);
    float pool = paper(flow);
    float vein = paper(flow * 3.7 + 1.7 * pool);
    float detail = paper(flow * 13.1 + 1.2 * vein);
    float textureDelay = 0.22 * pool + 0.091 * vein + 0.041 * detail - 0.176;
    float edge = arrival + textureDelay;
    // Keep the bloom spreading into the last quarter of the edit. Reserve
    // extra travel near the endpoints for even the most delayed droplets.
    float reach = 0.52 * length(metric);
    float front = mix(-0.082, reach + 0.033, progress)
                - 0.15 * (1.0 - smoothstep(0.0, 0.14, progress))
                + 0.32 * smoothstep(0.82, 1.0, progress);
    float wet = front - edge;
    float fill = smoothstep(-0.026, 0.022, wet);
    float fringe = smoothstep(-0.05, 0.0, wet) * (1.0 - smoothstep(0.0, 0.066, wet));
    vec4 c = mix(getFromColor(p), getToColor(p), fill);
    // Capillary pooling is strongest on the wet side of the edge.
    c.rgb *= 1.0 - fringe * vec3(0.49, 0.43, 0.35) * (0.62 + 0.38 * detail);
    return c;
}
