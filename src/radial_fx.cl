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

#define ZOOM 0
#define SPIN 1
#define RAYS 2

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
    if (k == 0.f) {
        write_imagef(dst, pixel, original);
        return;
    }

    const float2 size = convert_float2(get_image_dim(src));
    const float2 center = (float2)(as_float(controlWord(controls, 0)), as_float(controlWord(controls, 1))) * size;
    const float2 offset = convert_float2(pixel) + .5f - center;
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
