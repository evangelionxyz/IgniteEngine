Texture2D inputTexture : register(t0);
SamplerState sampler0  : register(s0);

cbuffer KawaseBuffer : register(b0)
{
    float2 inverseTexSize;
    float offsetScale;
    float padding;
};

struct PixelInput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD;
};

float4 main(PixelInput input) : SV_TARGET
{
    float2 hp = inverseTexSize * 0.5 * offsetScale;
    float4 sum = 0.0;
    sum += inputTexture.SampleLevel(sampler0, input.uv + float2(-hp.x * 2.0, 0.0), 0);
    sum += inputTexture.SampleLevel(sampler0, input.uv + float2(-hp.x, hp.y), 0) * 2.0;
    sum += inputTexture.SampleLevel(sampler0, input.uv + float2(0.0, hp.y * 2.0), 0);
    sum += inputTexture.SampleLevel(sampler0, input.uv + float2(hp.x, hp.y), 0) * 2.0;
    sum += inputTexture.SampleLevel(sampler0, input.uv + float2(hp.x * 2.0, 0.0), 0);
    sum += inputTexture.SampleLevel(sampler0, input.uv + float2(hp.x, -hp.y), 0) * 2.0;
    sum += inputTexture.SampleLevel(sampler0, input.uv + float2(0.0, -hp.y * 2.0), 0);
    sum += inputTexture.SampleLevel(sampler0, input.uv + float2(-hp.x, -hp.y), 0) * 2.0;
    return sum / 12.0;
}
