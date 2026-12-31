// What every shader has without declaring it; the C++ side is RootSignature::create_global().
// The generated slot headers include this file.
#ifndef ROOT_SIGNATURE_HLSL
#define ROOT_SIGNATURE_HLSL

// Same order as Samplers::static_samplers (HAL.Sampler.ixx).
SamplerState linearSampler:register(s0);
SamplerState pointClampSampler:register(s1);
SamplerState linearClampSampler:register(s2);
SamplerState anisoBordeSampler:register(s3);
SamplerState pointBorderSampler:register(s4);
SamplerComparisonState vsmShadowSampler:register(s5);
SamplerState linearBorderBlackSampler:register(s6);

#ifdef __spirv__
// The root constants, root_constant_count of them (SlotID.ixx). On D3D12 each slot header declares its own.
struct _HALPush {
    uint s0;  uint s1;  uint s2;  uint s3;
    uint s4;  uint s5;  uint s6;  uint s7;
    uint s8;  uint s9;  uint s10; uint s11;
    uint s12; uint s13; uint s14; uint s15;
};
[[vk::push_constant]] ConstantBuffer<_HALPush> _hal_push;
#endif

#endif
