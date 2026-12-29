// Copyright (c) 2026 Evangelion Manuhutu
// 3-vertex SV_VertexID fullscreen triangle vertex shader shared by VGeom merge, normal prepass, and resolve passes.

struct VSOut
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD0;
};

VSOut main(uint vertexID : SV_VertexID)
{
    VSOut o;
    float2 pos = float2((vertexID == 1u) ? 3.0f : -1.0f, (vertexID == 2u) ? -3.0f : 1.0f);
    o.position = float4(pos, 0.0f, 1.0f);
    o.uv = float2(pos.x * 0.5f + 0.5f, 0.5f - pos.y * 0.5f);
    return o;
}
