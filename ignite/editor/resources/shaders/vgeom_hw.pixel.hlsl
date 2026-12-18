// Copyright (c) 2026 Evangelion Manuhutu
// Writes packed Visibility Buffer ID (R32_UINT) alongside hardware depth.

struct VGeomVSOutput
{
    float4 position : SV_POSITION;
    nointerpolation uint visID : TEXCOORD0;
};

uint main(VGeomVSOutput input) : SV_Target0
{
    return input.visID;
}
