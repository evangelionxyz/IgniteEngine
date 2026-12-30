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
    float2 halfPixel = inverseTexSize * 0.5 * offsetScale;
    float4 sum = inputTexture.SampleLevel(sampler0, input.uv, 0) * 4.0;
    sum += inputTexture.SampleLevel(sampler0, input.uv - halfPixel, 0);
    sum += inputTexture.SampleLevel(sampler0, input.uv + halfPixel, 0);
    sum += inputTexture.SampleLevel(sampler0, input.uv + float2(halfPixel.x, -halfPixel.y), 0);
    sum += inputTexture.SampleLevel(sampler0, input.uv - float2(halfPixel.x, -halfPixel.y), 0);
    return sum / 8.0;
}
