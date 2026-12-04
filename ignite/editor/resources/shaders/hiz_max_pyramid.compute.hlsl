// Copyright (c) 2026 Evangelion Manuhutu
// Conservative Max-Z Hi-Z depth pyramid for occlusion culling (standard Z [0, 1]: 0=near, 1=far).
// Uses MAX depth of 2x2 (plus extra edge tap on odd dimensions) so occluders are never overestimated.

cbuffer HiZMaxParams : register(b0)
{
    uint2 srcSize;
    uint2 dstSize;
    uint passMode; // 0 = full-res HW depth -> mip 0, 1 = mip m-1 -> mip m
    uint3 _pad;
};

Texture2D<float> t_SrcDepth : register(t0);

#ifdef TARGET_VULKAN
    [[vk::image_format("r32f")]]
#endif
RWTexture2D<float> u_DstMaxDepth : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    if (DTid.x >= dstSize.x || DTid.y >= dstSize.y)
        return;

    int2 maxSrc = int2(max(int(srcSize.x) - 1, 0), max(int(srcSize.y) - 1, 0));
    int2 basePx = int2(DTid.xy) * 2;
    if (passMode == 0u)
    {
        float2 scale = float2(srcSize) / max(float2(dstSize), float2(1.0f, 1.0f));
        basePx = int2(floor(float2(DTid.xy) * scale));
    }

    int2 p00 = clamp(basePx + int2(0, 0), int2(0, 0), maxSrc);
    int2 p10 = clamp(basePx + int2(1, 0), int2(0, 0), maxSrc);
    int2 p01 = clamp(basePx + int2(0, 1), int2(0, 0), maxSrc);
    int2 p11 = clamp(basePx + int2(1, 1), int2(0, 0), maxSrc);

    float maxD = max(
        max(t_SrcDepth.Load(int3(p00, 0)).r, t_SrcDepth.Load(int3(p10, 0)).r),
        max(t_SrcDepth.Load(int3(p01, 0)).r, t_SrcDepth.Load(int3(p11, 0)).r));

    // Conservative extra taps when source dimension is odd
    if ((srcSize.x & 1u) != 0u && DTid.x == dstSize.x - 1u)
    {
        int2 px2 = clamp(basePx + int2(2, 0), int2(0, 0), maxSrc);
        int2 px3 = clamp(basePx + int2(2, 1), int2(0, 0), maxSrc);
        maxD = max(maxD, max(t_SrcDepth.Load(int3(px2, 0)).r, t_SrcDepth.Load(int3(px3, 0)).r));
    }
    if ((srcSize.y & 1u) != 0u && DTid.y == dstSize.y - 1u)
    {
        int2 py2 = clamp(basePx + int2(0, 2), int2(0, 0), maxSrc);
        int2 py3 = clamp(basePx + int2(1, 2), int2(0, 0), maxSrc);
        maxD = max(maxD, max(t_SrcDepth.Load(int3(py2, 0)).r, t_SrcDepth.Load(int3(py3, 0)).r));
    }

    u_DstMaxDepth[DTid.xy] = maxD;
}
