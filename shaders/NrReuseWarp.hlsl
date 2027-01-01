// NR inference reuse, picture step (docs/NR_INFERENCE_REUSE_2026-11-07.md).
//
// A frame that skips NR inference shows its own source plus the change the
// last inferred frame made, carried along the displacement to that frame:
//     out(x) = S(x) + w(x) * (O_key(q) - S_key(q)),   q = x + D(x)
// S is this frame's NR chain input, O_key / S_key the chain output and input
// of the inferred frame. The change, not the old picture, is carried, so the
// frame's own source detail and position are always current.
//
// w falls to 0 where the carried key source does not match this frame's
// source (uncovered background, a wrong vector, a cut) or where q leaves the
// frame. Showing the unenhanced source there made those areas flicker every second
// picture. Showing the old picture instead leaves ghosts (measured: 2.5 times the error).
// So they keep their own source and take the change NR made to pixels around q that are
// as bright as this one: similarChange(). The next frame always infers again.
//
// The NR protection regions are applied again at this frame's own pixels, so
// a carried change never reaches into a protected region.
#include "NrProtection.hlsli"
Texture2D<float4> Source : register(t0);
Texture2D<float4> KeyOutput : register(t1);
Texture2D<float4> KeySource : register(t2);
Texture2D<float4> Displacement : register(t3); // flow extent: xy current->key, z validity
RWTexture2D<float4> Output : register(u0);
cbuffer Settings : register(b0) {
    uint Width;       // NR chain extent
    uint Height;
    uint FlowWidth;   // displacement extent
    uint FlowHeight;
    float Low;        // perceptual box-luma mismatch: full weight below Low,
    float High;       // none above High
    uint Unused0;
    uint Unused1;
    float ProtectionEnabled;
    float ProtectionFeather;
    float DetailLow;  // perceptual detail mismatch: fine change kept below DetailLow,
    float DetailHigh; // only the neighbourhood change above DetailHigh
    float4 Regions[4];
};
SamplerState PointClamp : register(s0);
SamplerState LinearClamp : register(s1);

float Luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
// Compare in a display-like encoding so one threshold means the same in
// shadows and highlights; the stored values stay linear.
float Encode(float v) { return pow(max(v, 0), 1.0 / 2.2); }

groupshared float3 sSource[18][18];

// A cut: where both shots are dark or flat, single pixels match by chance and the change of the
// old shot stayed as a ghost over the new one. So the whole picture is asked first, on 8 x 8
// small areas followed along the motion. Measured on game footage at 30 pictures a second, where
// motion between two is largest: what the motion still follows stays below 0.40 of the picture's
// own contrast, cuts start near 0.6. Lower, fast motion lost its enhancement every second picture.
groupshared uint sDifference, sSum, sSquares, sAreas;
void compareArea(uint n) {
    const float2 size = float2(Width, Height), uv = (float2(n % 8u, n / 8u) + 0.5) / 8;
    const float4 d = Displacement.SampleLevel(LinearClamp, uv, 0);
    const float2 to = all(isfinite(d.xy)) ? d.xy / float2(FlowWidth, FlowHeight) : 0;
    if (any(uv + to < 0.02) || any(uv + to > 0.98)) return; // came into the picture: nothing to compare with
    float3 now = 0, key = 0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x) {
            const float2 q = uv + float2(x, y) * float2(size.y / size.x, 1) / 160;
            now += Source.SampleLevel(LinearClamp, q, 0).rgb;
            key += KeySource.SampleLevel(LinearClamp, q + to, 0).rgb;
        }
    const float a = saturate(Encode(Luma(now / 9))), b = saturate(Encode(Luma(key / 9)));
    const uint v = uint(a * 1023 + 0.5);
    InterlockedAdd(sDifference, uint(abs(a - b) * 1023 + 0.5));
    InterlockedAdd(sSum, v);
    InterlockedAdd(sAreas, 1u);
    InterlockedAdd(sSquares, v * v);
}
float sameShot() {
    const float areas = max(1u, sAreas), mean = sSum / areas, contrast = sqrt(max(0, sSquares / areas - mean * mean));
    return 1 - smoothstep(0.4, 0.56, sDifference / areas / max(8, contrast));
}

// The change around `at` in the key frame, weighted by how close the brightness is. 32 points on
// four circles. Where few of them are alike, or where they disagree (violent motion: the place
// itself is wrong), little or nothing is taken; and never all of it, a wrong change shows more
// than a missing one. On the real NR of 34 fast game pictures: 27 % less error in those areas.
float3 similarChange(float2 at, float brightness, float2 size) {
    static const float circles[4] = { 4, 10, 22, 44 }; // at 720 lines
    float3 sum = 0;
    float weights = 1e-4, squares = 0;
    [loop] for (uint i = 0; i < 32u; ++i) {
        float s, c;
        sincos((float(i & 7u) + 0.5 * float((i >> 3) & 1u)) * 0.78539816, s, c);
        const float2 q = (at + float2(c, s) * circles[i >> 3] * max(1, size.y / 720)) / size;
        const float3 ks = KeySource.SampleLevel(LinearClamp, q, 0).rgb;
        const float3 change = KeyOutput.SampleLevel(LinearClamp, q, 0).rgb - ks;
        const float off = (Encode(Luma(ks)) - brightness) / 0.04;
        const float weight = all(isfinite(change)) ? exp(-off * off) : 0;
        sum += weight > 0 ? change * weight : 0;
        weights += weight;
        const float l = weight > 0 ? Luma(change) : 0;
        squares += l * l * weight;
    }
    const float3 mean = sum / weights;
    const float level = Luma(mean) * Luma(mean), spread = max(0, squares / weights - level);
    return mean * (0.75 * saturate(weights / 3) * level / (level + spread + 1e-9));
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 gtid : SV_GroupThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane == 0) { sDifference = 0; sSum = 0; sSquares = 0; sAreas = 0; }
    GroupMemoryBarrierWithGroupSync();
    if (lane < 64u) compareArea(lane);
    const int2 last = int2(Width, Height) - 1;
    const int2 groupOrigin = int2(gid.xy) * 16 - 1;
    for (uint i = lane; i < 324u; i += 256u) {
        const uint ly = i / 18u;
        const uint lx = i - ly * 18u;
        sSource[ly][lx] = Source[clamp(groupOrigin + int2(int(lx), int(ly)), int2(0, 0), last)].rgb;
    }
    GroupMemoryBarrierWithGroupSync();

    if (id.x >= Width || id.y >= Height) return;
    const float4 source = Source[id.xy];
    const float2 size = float2(Width, Height);
    const float2 uv = (float2(id.xy) + 0.5) / size;
    const float4 d = Displacement.SampleLevel(LinearClamp, uv, 0);
    const float2 at = float2(id.xy) + 0.5 + d.xy * size / float2(FlowWidth, FlowHeight);
    // What may be enhanced at all, and below it how far the motion can be trusted.
    const float allowed = sameShot() * (1 - NrProtection(float2(id.xy) + 0.5, uint2(Width, Height), ProtectionEnabled, ProtectionFeather, Regions));
    const bool known = all(isfinite(at));
    float w = saturate(d.z);
    if (!known || any(at < 0) || any(at > size)) w = 0;
    float3 result = source.rgb;
    if (allowed > 0) {
        const float2 from = known ? at : float2(id.xy) + 0.5;
        float3 current = 0, keySource = 0, keyOutput = 0;
        float3 centreSource = 0, centreOutput = 0;
        const float2 invSize = 1.0 / size;
        [unroll] for (int y = -1; y <= 1; ++y)
            [unroll] for (int x = -1; x <= 1; ++x) {
                const float2 q = (from + float2(x, y)) * invSize;
                current += sSource[gtid.y + uint(y + 1)][gtid.x + uint(x + 1)];
                const float3 ks = KeySource.SampleLevel(LinearClamp, q, 0).rgb;
                const float3 ko = KeyOutput.SampleLevel(LinearClamp, q, 0).rgb;
                keySource += ks;
                keyOutput += ko;
                if (x == 0 && y == 0) { centreSource = ks; centreOutput = ko; }
            }
        current /= 9; keySource /= 9; keyOutput /= 9;
        // The neighbourhood must match: otherwise the change belongs to other content.
        const float encCurrent = Encode(Luma(current));
        const float encKeySource = Encode(Luma(keySource));
        const float mismatch = abs(encCurrent - encKeySource);
        w *= 1 - smoothstep(Low, High, mismatch);
        // The change is split. Its neighbourhood mean (tone, colour) is carried
        // wherever the neighbourhood matches. Its fine detail is carried only
        // where this pixel's own detail matches the key's, so detail that does
        // not follow the motion (grain, noise, flicker) is never stamped onto new
        // detail; such pixels keep their own detail with the carried tone.
        const float detailCurrent = Encode(Luma(source.rgb)) - encCurrent;
        const float detailKey = Encode(Luma(centreSource)) - encKeySource;
        const float detailWeight = 1 - smoothstep(DetailLow, DetailHigh, abs(detailCurrent - detailKey));
        const float3 coarse = keyOutput - keySource;
        const float3 change = coarse + detailWeight * ((centreOutput - centreSource) - coarse);
        if (!all(isfinite(change))) w = 0;
        float3 carried = w > 0 ? w * change : 0;
        if (w < 0.99) carried += (1 - w) * similarChange(from, encCurrent, size);
        result = source.rgb + allowed * carried;
    }
    // SDR only (the host refuses HDR): same floor as NrResidualComposite.
    Output[id.xy] = float4(max(0, result), source.a);
}
