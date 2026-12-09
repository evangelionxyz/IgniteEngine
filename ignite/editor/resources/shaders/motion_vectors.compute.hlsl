// Copyright (c) 2026 Evangelion Manuhutu
// Camera-reprojection screen-space motion vectors (UV delta: prevUV - currUV)

Texture2D<float> g_DepthTex : register(t0);
RWTexture2D<float2> g_MotionVectors : register(u0);

cbuffer MotionVectorParams : register(b0)
{
    float4x4 currClipToPrevClip;
    uint2 resolution;
    uint historyValid;
    uint _pad;
};

[numthreads(8, 8, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    if (dispatchThreadId.x >= resolution.x || dispatchThreadId.y >= resolution.y)
        return;

    if (historyValid == 0u)
    {
        g_MotionVectors[dispatchThreadId.xy] = float2(0.0f, 0.0f);
        return;
    }

    float depth = g_DepthTex.Load(int3(dispatchThreadId.xy, 0));
    float2 uv = (float2(dispatchThreadId.xy) + 0.5f) / float2(resolution);
    float4 currClip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, depth, 1.0f);
    float4 prevClip = mul(currClipToPrevClip, currClip);

    float2 mv = float2(0.0f, 0.0f);
    if (prevClip.w > 1e-5f)
    {
        float2 prevNdc = prevClip.xy / prevClip.w;
        float2 prevUV = float2(prevNdc.x * 0.5f + 0.5f, 0.5f - prevNdc.y * 0.5f);
        mv = prevUV - uv;
    }

    g_MotionVectors[dispatchThreadId.xy] = mv;
}
