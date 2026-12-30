export module HAL:Sampler;

import :Types;
import Core;

export namespace HAL
{
	enum class Filter: uint
	{
		POINT,
		LINEAR,
		ANISOTROPIC
	};

	enum class TextureAddressMode : uint
	{
		WRAP,
		MIRROR,
		CLAMP,
		BORDER,
		MIRROR_ONCE
	};

	struct SamplerDesc
	{
		Filter             min_filter;
		Filter             mag_filter;
		Filter             mip_filter;

		TextureAddressMode address_u;
		TextureAddressMode address_v;
		TextureAddressMode address_w;

		float              mip_lod_bias;
		uint               max_anisotropy;
		ComparisonFunc     comparison_func;
		float4 border_color;
		float              min_lod;
		float              max_lod;
	};
}

export namespace HAL
{
	namespace Samplers
	{
		extern SamplerDesc SamplerLinearWrapDesc;
		extern SamplerDesc SamplerAnisoWrapDesc;
		extern SamplerDesc SamplerAnisoBorderDesc;
		extern SamplerDesc SamplerShadowDesc;
		extern SamplerDesc SamplerLinearClampDesc;
		extern SamplerDesc SamplerVolumeWrapDesc;
		extern SamplerDesc SamplerPointClampDesc;
		extern SamplerDesc SamplerPointBorderDesc;
		extern SamplerDesc SamplerLinearBorderDesc;
		extern SamplerDesc SamplerLinearBorderBlackDesc;
		extern SamplerDesc SamplerShadowComparisonDesc;

		// The samplers every shader has without binding anything: element N is register(sN). root_signature.hlsl
		// names them for the shaders.
		inline constexpr std::array<const SamplerDesc*, 7> static_samplers = {
			&SamplerLinearWrapDesc,
			&SamplerPointClampDesc,
			&SamplerLinearClampDesc,
			&SamplerAnisoBorderDesc,
			&SamplerPointBorderDesc,
			&SamplerShadowComparisonDesc,
			&SamplerLinearBorderBlackDesc,
		};

		// Turns the anisotropic samplers into trilinear ones. Anisotropic filtering is vendor-defined (NVIDIA, AMD and
		// Adreno differ by up to 83/255 on the same footprint), which a golden image cannot hold across; trilinear is
		// what the APIs define. Call it before the device is created: both backends build their static samplers
		// from these descriptors.
		void make_anisotropic_trilinear();
	}

	namespace Blends
	{
		extern RenderTarget None;
		extern RenderTarget Additive;
		extern RenderTarget AlphaBlend;
	}
}

namespace HAL
{
	namespace Samplers
	{
		SamplerDesc SamplerPointClampDesc = SamplerDesc{ Filter::POINT, Filter::POINT, Filter::POINT,
			TextureAddressMode::CLAMP, TextureAddressMode::CLAMP , TextureAddressMode::CLAMP,	0.0f,16, ComparisonFunc::NONE, float4(1,1,1,1), 0, std::numeric_limits<float>::max() };
		SamplerDesc SamplerPointBorderDesc = SamplerDesc{ Filter::POINT, Filter::POINT, Filter::POINT,
			TextureAddressMode::BORDER, TextureAddressMode::BORDER , TextureAddressMode::BORDER,0.0f,16, ComparisonFunc::NONE, float4(1,1,1,1), 0, std::numeric_limits<float>::max() };

		SamplerDesc SamplerLinearWrapDesc = SamplerDesc{ Filter::LINEAR, Filter::LINEAR, Filter::LINEAR,
			TextureAddressMode::WRAP, TextureAddressMode::WRAP , TextureAddressMode::WRAP,0.0f,16, ComparisonFunc::NONE, float4(1,1,1,1), 0, std::numeric_limits<float>::max() };
		SamplerDesc SamplerLinearClampDesc = SamplerDesc{ Filter::LINEAR, Filter::LINEAR, Filter::LINEAR,
			TextureAddressMode::CLAMP, TextureAddressMode::CLAMP , TextureAddressMode::CLAMP,0.0f,16, ComparisonFunc::NONE, float4(1,1,1,1), 0, std::numeric_limits<float>::max() };
		SamplerDesc SamplerLinearBorderDesc = SamplerDesc{ Filter::LINEAR, Filter::LINEAR, Filter::LINEAR,
			TextureAddressMode::BORDER, TextureAddressMode::BORDER , TextureAddressMode::BORDER,0.0f,16, ComparisonFunc::NONE, float4(1,1,1,1), 0, std::numeric_limits<float>::max() };
		// Off-texture taps read zero: for screen-space blurs (bloom, flare
		// streaks) where clamping would smear a bright edge pixel along the border.
		SamplerDesc SamplerLinearBorderBlackDesc = SamplerDesc{ Filter::LINEAR, Filter::LINEAR, Filter::LINEAR,
			TextureAddressMode::BORDER, TextureAddressMode::BORDER , TextureAddressMode::BORDER,0.0f,16, ComparisonFunc::NONE, float4(0,0,0,0), 0, std::numeric_limits<float>::max() };

		SamplerDesc SamplerAnisoWrapDesc = SamplerDesc{ Filter::ANISOTROPIC, Filter::ANISOTROPIC, Filter::ANISOTROPIC,
			TextureAddressMode::WRAP, TextureAddressMode::WRAP , TextureAddressMode::WRAP,0.0f,16, ComparisonFunc::NONE, float4(1,1,1,1), 0, std::numeric_limits<float>::max() };
		SamplerDesc SamplerAnisoBorderDesc = SamplerDesc{ Filter::ANISOTROPIC, Filter::ANISOTROPIC, Filter::ANISOTROPIC,
			TextureAddressMode::WRAP, TextureAddressMode::WRAP , TextureAddressMode::BORDER,0.0f,16, ComparisonFunc::NONE, float4(1,1,1,1), 0, std::numeric_limits<float>::max() };

		SamplerDesc SamplerShadowDesc = SamplerDesc{ Filter::LINEAR, Filter::LINEAR, Filter::POINT, TextureAddressMode::CLAMP, TextureAddressMode::CLAMP ,
			TextureAddressMode::CLAMP,0.0f,16, ComparisonFunc::NONE, float4(1,1,1,1), 0, std::numeric_limits<float>::max() };
		// Reversed-Z (clear=0, closer fragments have larger stored z): lit if
		// the compare value (current fragment depth) is >= the sampled
		// texel. Was LESS_EQUAL -- correct for direct-Z, never updated when
		// this project switched to reversed-Z, and unused anywhere until
		// now (confirmed: no .prism file referenced it), so safe to flip in
		// place rather than add a second desc.
		SamplerDesc SamplerShadowComparisonDesc = SamplerDesc{ Filter::LINEAR, Filter::LINEAR, Filter::LINEAR, TextureAddressMode::CLAMP, TextureAddressMode::CLAMP ,
			TextureAddressMode::CLAMP,0.0f,16, ComparisonFunc::GREATER_EQUAL, float4(1,1,1,1), 0, std::numeric_limits<float>::max() };
		SamplerDesc SamplerVolumeWrapDesc = SamplerDesc{ Filter::POINT, Filter::POINT, Filter::POINT, TextureAddressMode::WRAP, TextureAddressMode::WRAP ,
			TextureAddressMode::WRAP,0.0f,16, ComparisonFunc::LESS_EQUAL, float4(1,1,1,1), 0, std::numeric_limits<float>::max() };

		void make_anisotropic_trilinear()
		{
			for (auto* desc : { &SamplerAnisoWrapDesc, &SamplerAnisoBorderDesc })
				desc->min_filter = desc->mag_filter = desc->mip_filter = Filter::LINEAR;
		}
	};

	namespace Blends
	{
		RenderTarget None = RenderTarget{ false, Blend::One, Blend::One, Blend::One, Blend::One };
		RenderTarget Additive = RenderTarget{ true, Blend::One, Blend::One, Blend::One, Blend::One };
		RenderTarget AlphaBlend = RenderTarget{ true, Blend::InvSrcAlpha, Blend::SrcAlpha, Blend::One, Blend::One };
	}
}
