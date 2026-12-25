// Original CAI OpenCL pass. Both input images are unsigned normalized RGBA8.
// A tiny lossless sidecar supplies the center, start frame and sampled curve.
// The source is immutable, independent of all project text and clip names.
const sampler_t nearestEdge = CLK_NORMALIZED_COORDS_FALSE | CLK_ADDRESS_CLAMP_TO_EDGE | CLK_FILTER_NEAREST;

inline uint controlWord(read_only image2d_t controls, int x)
{
    uint4 rgba = convert_uint4_rte(read_imagef(controls, nearestEdge, (int2)(x, 0)) * 255.0f);
    return rgba.x | (rgba.y << 8) | (rgba.z << 16) | (rgba.w << 24);
}

// Approximate display-light energy and weight by coverage before bilinear
// interpolation. Hardware linear sampling of straight RGBA leaks hidden RGB.
inline float4 energy(float4 c)
{
    return (float4)(c.xyz * c.xyz * c.w, c.w);
}

inline float4 sampleEnergy(read_only image2d_t src, float2 point)
{
    point -= .5f;
    const float2 base = floor(point);
    const float2 t = point - base;
    const int2 p = convert_int2(base);
    const float4 a = energy(read_imagef(src, nearestEdge, p));
    const float4 b = energy(read_imagef(src, nearestEdge, p + (int2)(1, 0)));
    const float4 c = energy(read_imagef(src, nearestEdge, p + (int2)(0, 1)));
    const float4 d = energy(read_imagef(src, nearestEdge, p + (int2)(1, 1)));
    return mix(mix(a, b, t.x), mix(c, d, t.x), t.y);
}

inline float3 emitter(float4 e)
{
    const float luma = dot(e.xyz, (float3)(.2126f, .7152f, .0722f)) / fmax(e.w, .0001f);
    return e.xyz * smoothstep(.39f, .75f, luma);
}

// A receiver keeps its matte and base color under partially covered samples.
// This avoids both transparent-color bleed and a hard switch at alpha zero.
inline float3 covered(float4 e, float3 base)
{
    return native_sqrt(fmax(0.f, e.xyz + base * base * (1.f - e.w)));
}

inline float4 sectorNoise(uint sector)
{
    uint4 bits = sector + (uint4)(37u, 1207u, 91u, 319u);
    bits ^= bits >> 16;
    bits *= 0x7feb352du;
    bits ^= bits >> 15;
    bits *= 0x846ca68bu;
    bits ^= bits >> 16;
    return convert_float4(bits >> 8) * .000000059604644775390625f;
}

// Integrate a tapered ink stroke across the pixel's angular footprint.
// Tiny slivers lose coverage rather than switching on and off.
inline float taper(float dx, float reach, float tip, float width, float aa)
{
    const float w = width * clamp((reach - tip) / (1.14f - tip), 0.f, 1.f);
    return clamp((w + aa - fabs(dx)) * .5f / aa, 0.f, fmin(1.f, w / aa));
}

inline float3 inkLines(float3 rgb, float2 offset, float2 size, float2 center, float amount)
{
    const float2 u = offset / size;
    const float2 side = select(center, size - center, offset >= 0.f);
    const float2 d = fabs(offset) / fmax(side, size * .32f);
    const float reach = mix(fmax(d.x, d.y), length(d), .46f);
    if (reach < .38f) return rgb;

    // A fixed cluster per sector. No frame index, no stochastic reseeding.
    const float phase = 24.f * (atan2pi(u.y, u.x) + 1.f);
    const uint sector = convert_uint_rtz(phase) % 48u;
    const float4 vars = sectorNoise(sector);
    const float4 detail = sectorNoise(sector + 48u);
    const float dx = (phase - floor(phase) - .5f + (vars.x - .5f) * .29f)
                     * (detail.x < .5f ? 1.f : -1.f);
    const float aa = clamp(3.82f * (fabs(u.y) / size.x + fabs(u.x) / size.y)
                           / dot(u, u), .001f, .09f);
    const float tip = .395f + .39f * vars.y + .145f * (1.f - amount);
    const float thick = (.029f + .072f * vars.z) * (.63f + .37f * amount)
                       * (.82f + .58f * detail.z * detail.z);
    const float lead = taper(dx, reach, tip, thick, aa);
    const float twin = taper(dx - .12f - .095f * detail.y, reach,
                             tip + .14f * detail.w, .016f + .023f * vars.w, aa);
    const float thin = taper(dx + .14f + .088f * vars.y, reach,
                             .58f + .29f * detail.y, .011f + .013f * vars.x, aa);
    const float ink = taper(dx + .032f + .47f * thick, reach, tip + .025f, thick * .92f, aa);
    const float density = amount * (.57f + .43f * vars.w);
    const float3 shadow = rgb * (1.f - .69f * density * ink);
    const float core = fmax(lead, fmax((.35f + .57f * detail.z) * twin, detail.w * thin));
    return mix(shadow, (float3)(1.f), density * core);
}

inline float3 expandingWave(read_only image2d_t src, float3 rgb, float2 offset,
                            float2 size, float2 center, float progress)
{
    const float radius = length(offset);
    const float limit = length(fmax(center, size - center));
    const float width = fmin(size.x, size.y) * (.052f + .055f * progress);
    const float z = (radius - progress * limit) / width;
    if (fabs(z) > 3.f || radius < .001f) return rgb;
    const float envelope = smoothstep(0.f, .135f, progress)
        * (1.f - smoothstep(.70f, 1.f, progress)) * smoothstep(0.f, width, radius);
    // A single refractive front. The derivative of the displacement
    // remains below one so the image stretches without turning inside out.
    const float pulse = .79f * envelope * native_exp(-1.35f * z * z);
    const float2 dir = offset / radius;
    const float2 displacement = -dir * width * z * pulse;
    const float2 point = center + offset;
    const float2 room = select(point - .5f, size - .5f - point, displacement >= 0.f);
    const float2 fraction = fabs(displacement) / fmax(.001f, room);
    const float bound = fmax(fraction.x, fraction.y);
    const float2 source = point + displacement * native_rsqrt(1.f + bound * bound);
    // Take a wider footprint on the compressed shoulders of the pulse.
    const float squeeze = fmax(0.f, (2.7f * z * z - 1.f) * pulse);
    const float2 halfStep = dir * (.5f * native_sqrt(squeeze));
    const float4 e = squeeze < .001f ? sampleEnergy(src, source)
        : .5f * (sampleEnergy(src, source - halfStep) + sampleEnergy(src, source + halfStep));
    const float3 warped = covered(e, rgb);
    const float front = native_exp(-19.f * (z - .24f) * (z - .24f));
    const float wake = native_exp(-5.f * (z + .42f) * (z + .42f));
    return warped + envelope * (.085f * front * (1.f - warped) - .075f * wake * warped);
}

inline float3 spectralEdge(read_only image2d_t src, float3 rgb, float2 offset,
                           float2 size, float2 center, float amount)
{
    const float r = fmin(1.f, length(offset / size) * 1.41421356f);
    const float span = fmin(size.x, size.y) * .052f * r * r * smoothstep(.16f, .56f, r);
    const float spread = span * amount * (.53f + .47f * amount);
    if (spread < .02f) return rgb;
    const float2 axis = normalize(offset) * spread;
    const int steps = clamp(convert_int_rtp(span), 10, 112);
    float3 light = (float3)(0.f);
    float3 norm = (float3)(0.f);
    // Overlapping spectral lobes give the outer colors soft fringes while
    // keeping the green response centered. Integrate in coverage-weighted
    // light, with stable sample positions independent of the animation.
    for (int i = -steps; i <= steps; ++i) {
        const float t = (float)i / (float)steps;
        float3 w = fmax(0.f, 1.f - fabs(t - (float3)(-.69f, 0.f, .69f)) * 1.74f);
        w *= w;
        const float2 q = center + offset + axis * t;
        const float2 edge = fmin(q, size - q);
        const float bounds = clamp(fmin(edge.x, edge.y) + .5f, 0.f, 1.f);
        const float4 e = sampleEnergy(src, q) * bounds;
        light += w * (e.xyz + rgb * rgb * (1.f - e.w));
        norm += w;
    }
    return mix(rgb, native_sqrt(light / norm), (float3)(.94f, .37f, .94f));
}

#define ZOOM 0
#define SPIN 1
#define RAYS 2
#define FOCUS_LINES 3
#define SHOCKWAVE 4
#define PRISM 5

inline void radial(write_only image2d_t dst, uint index, read_only image2d_t src,
                   read_only image2d_t controls, const int mode)
{
    const int2 pixel = (int2)(get_global_id(0), get_global_id(1));
    const float4 original = read_imagef(src, nearestEdge, pixel);
    const int start = (int)controlWord(controls, 2);
    const int slot = clamp((int)index - start, 0, get_image_width(controls) - 4);
    const float k = as_float(controlWord(controls, 3 + slot));
    // Chroma subsampling happens after the stack. Never feed it unseen
    // saturated colors from a fully transparent pixel.
    if (original.w == 0.f) {
        write_imagef(dst, pixel, (float4)(0.f));
        return;
    }
    if (k == 0.f || (mode == SHOCKWAVE && k == 100.f)) {
        write_imagef(dst, pixel, original);
        return;
    }

    const float2 size = convert_float2(get_image_dim(src));
    const float2 center = (float2)(as_float(controlWord(controls, 0)), as_float(controlWord(controls, 1))) * size;
    const float2 offset = convert_float2(pixel) + .5f - center;
    if (mode == FOCUS_LINES || mode == SHOCKWAVE || mode == PRISM) {
        const float amount = k * .01f;
        const float3 rgb = mode == FOCUS_LINES ? inkLines(original.xyz, offset, size, center, amount)
            : mode == SHOCKWAVE ? expandingWave(src, original.xyz, offset, size, center, amount)
            : spectralEdge(src, original.xyz, offset, size, center, amount);
        write_imagef(dst, pixel, (float4)(rgb, original.w));
        return;
    }
    const float extent = mode == ZOOM ? k * .01f : (mode == SPIN ? -k * .01745329252f : .48f);
    const int taps = clamp(convert_int_rte(length(offset) * fabs(extent) + 4.f), 8, 96);
    // A fixed per-pixel phase avoids both hard sample bands and frame-to-frame sparkle.
    float phase = dot(convert_float2(pixel), (float2)(.75487767f, .56984029f));
    phase -= floor(phase);
    float4 sum = (float4)(0.f);
    float norm = 0.f;
    for (int i = 0; i < taps; ++i) {
        const float t = ((float)i + phase) / (float)taps;
        const float weight = 1.f - .82f * t * t;
        float2 q;
        if (mode == SPIN) {
            // Rotate in pixel space, with positive values trailing clockwise.
            const float angle = extent * t;
            const float c = native_cos(angle), s = native_sin(angle);
            q = center + (float2)(c * offset.x - s * offset.y, s * offset.x + c * offset.y);
            // Reflect beyond each image edge instead of stretching a single row.
            const float2 uv = q / size;
            q = (1.f - fabs(uv - 1.f - 2.f * floor(uv * .5f))) * size;
        } else {
            q = center + offset * (1.f - t * extent);
        }
        const float4 sample = sampleEnergy(src, q);
        if (mode == RAYS)
            sum.xyz += weight * emitter(sample);
        else
            sum += weight * sample;
        norm += weight;
    }

    float4 result = original;
    if (mode == RAYS) {
        // Keep uniformly lit surfaces unchanged. Only add light transported
        // from a stronger emitter, limited to the receiving pixel's headroom.
        const float3 spill = fmax(sum.xyz / norm - emitter(energy(original)), 0.f);
        result.xyz += (1.f - original.xyz) * (1.f - native_exp(-spill * k * 4.f));
    } else if (sum.w > .0001f) {
        result.xyz = native_sqrt(sum.xyz / sum.w);
    }
    write_imagef(dst, pixel, result);
}

kernel void zoom(write_only image2d_t dst, uint index, read_only image2d_t src, read_only image2d_t controls)
{
    radial(dst, index, src, controls, ZOOM);
}
kernel void spin(write_only image2d_t dst, uint index, read_only image2d_t src, read_only image2d_t controls)
{
    radial(dst, index, src, controls, SPIN);
}
kernel void rays(write_only image2d_t dst, uint index, read_only image2d_t src, read_only image2d_t controls)
{
    radial(dst, index, src, controls, RAYS);
}
kernel void focusLines(write_only image2d_t dst, uint index, read_only image2d_t src, read_only image2d_t controls)
{
    radial(dst, index, src, controls, FOCUS_LINES);
}
kernel void shockwave(write_only image2d_t dst, uint index, read_only image2d_t src, read_only image2d_t controls)
{
    radial(dst, index, src, controls, SHOCKWAVE);
}
kernel void prism(write_only image2d_t dst, uint index, read_only image2d_t src, read_only image2d_t controls)
{
    radial(dst, index, src, controls, PRISM);
}
