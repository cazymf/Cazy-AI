// CAZY AI • Glass Prism
// A tilted glass edge carries a refracted view of each shot. Distances are
// measured in units of the short side so the facets survive a portrait crop.
vec2 reflectEdges(vec2 q)
{
    return 1.0 - abs(mod(q, 2.0) - 1.0);
}

vec4 transition(vec2 p)
{
    if (progress <= 0.0) return getFromColor(p);
    if (progress >= 1.0) return getToColor(p);

    vec2 metric = vec2(ratio, 1.0) / min(ratio, 1.0);
    vec2 normal = normalize(vec2(1.0, mix(-0.47, -0.26, progress)));
    float span = 0.5 * dot(abs(normal), metric) + 0.19;
    float travel = mix(-span, span, smoothstep(0.0, 1.0, progress));
    float d = dot((p - 0.5) * metric, normal) - travel;
    if (d < -0.18) return getToColor(p);
    if (d > 0.18) return getFromColor(p);

    float bevel = 1.0 - smoothstep(0.037, 0.18, abs(d));
    float face = smoothstep(-0.027, 0.027, d);
    vec2 refraction = normal / metric * bevel;
    vec2 blue = refraction * 0.007;
    vec2 a = p - refraction * (0.034 + 0.039 * face);
    vec2 b = p + refraction * (0.062 - 0.031 * face);
    vec4 nearFace = getFromColor(reflectEdges(a));
    vec4 farFace = getToColor(reflectEdges(b));
    nearFace.rb = vec2(getFromColor(reflectEdges(a + blue)).r,
                       getFromColor(reflectEdges(a - blue)).b);
    farFace.rb = vec2(getToColor(reflectEdges(b + blue)).r,
                      getToColor(reflectEdges(b - blue)).b);
    vec4 c = mix(farFace, nearFace, face);
    float edge = 1.0 - smoothstep(0.0, 0.006, abs(d));
    float glint = 1.0 - smoothstep(0.0, 0.011, abs(d + 0.092));
    vec3 tint = mix(vec3(0.33, 0.63, 0.88), vec3(0.85, 0.59, 0.42), face);
    c.rgb += (1.0 - c.rgb) * (tint * (0.12 * bevel + 0.15 * glint) + 0.32 * edge);
    return c;
}
