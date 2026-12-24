module Graphics:MipMapGenerator;


import Core;
import HAL;

using namespace HAL;

//void MipMapGenerator::generate(HAL::ComputeContext& compute_context, HAL::Texture::ptr tex)
//{
//	generate(compute_context, tex->texture_2d());
//}

// Cube mip chain in one dispatch per 4-mip batch (the shader's structural
// limit), instead of one batch per face: every mip view spans all six slices
// and the dispatch carries the face in Z.
void MipMapGenerator::generate_cube(HAL::ComputeContext& compute_context, HAL::CubeView view)
{
	PROFILE(L"MipMapGenerator_cube");

	compute_context.set_signature(Layouts::DefaultLayout);

	auto& desc = view.get_desc().as_texture();

	const uint32_t slices = desc.array_size;
	const uint32_t maps = desc.mip_levels - 1;
	const auto size = view.get_size();

	auto slice_span = [&](uint32_t mip)
	{
		HAL::TextureViewDesc vdesc;
		vdesc.mip_slice = mip;
		vdesc.mip_levels = 1;
		vdesc.first_array_slice = 0;
		vdesc.array_size = slices;

		return view.resource->create_view<HAL::Texture2DView>(compute_context.get_base(), vdesc);
	};

	for (uint32_t TopMip = 0; TopMip < maps;)
	{
		uint32_t SrcWidth = uint32_t(size.x >> TopMip);
		uint32_t SrcHeight = uint32_t(size.y >> TopMip);
		uint32_t DstWidth = SrcWidth >> 1;
		uint32_t DstHeight = SrcHeight >> 1;
		uint32_t NonPowerOfTwo = (SrcWidth & 1) | (SrcHeight & 1) << 1;

		{
			PROFILE(L"set_pipeline");

			compute_context.set_pipeline<PSOS::Utility::MipMapping>(
				PSOS::Utility::MipMapping::NonPowerOfTwo(NonPowerOfTwo)
				| PSOS::Utility::MipMapping::Gamma.use(desc.format.is_srgb())
				| PSOS::Utility::MipMapping::Slices.use(true)
				);
		}

		// How many times both sizes halve evenly.
		const uint AdditionalMips = std::countr_zero(DstWidth | DstHeight);
		uint32_t NumMips = 1 + (AdditionalMips > 3 ? 3 : AdditionalMips);

		if (TopMip + NumMips > maps)
			NumMips = maps - TopMip;

		if (DstWidth == 0)
			DstWidth = 1;

		if (DstHeight == 0)
			DstHeight = 1;

		// Value-initialised: the 2D fields and the unused array mips stay zero.
		Slots::Utility::MipMapping data{};
		data.GetSrcMipLevel() = TopMip;
		data.GetNumMipLevels() = NumMips;
		data.GetTexelSize() = { 1.0f / DstWidth, 1.0f / DstHeight };
		{
			PROFILE(L"create_mip");
			for (uint32_t i = 0; i < NumMips; i++)
			{
				data.GetOutMipArray()[i] = slice_span(TopMip + 1 + i).rw_texture_2d_array;
			}
			data.GetSrcMipArray() = slice_span(TopMip).texture_2d_array;
		}
		compute_context.set(data);

		compute_context.dispatch(ivec3(DstWidth, DstHeight, slices), ivec3(8, 8, 1));

		TopMip += NumMips;
	}
}

void MipMapGenerator::generate(HAL::ComputeContext& compute_context, HAL::Texture2DView  view)
{
	//return;
	PROFILE(L"MipMapGenerator");

	compute_context.set_signature(Layouts::DefaultLayout);
	uint32_t maps = view.get_mip_count() - 1;
	auto size = view.get_size();

	for (uint32_t TopMip = 0; TopMip < maps;)
	{

		uint32_t SrcWidth = uint32_t(size.x >> TopMip);
		uint32_t SrcHeight = uint32_t(size.y >> TopMip);
		uint32_t DstWidth = SrcWidth >> 1;
		uint32_t DstHeight = SrcHeight >> 1;
		uint32_t NonPowerOfTwo = (SrcWidth & 1) | (SrcHeight & 1) << 1;

		{
			PROFILE(L"set_pipeline");

			compute_context.set_pipeline<PSOS::Utility::MipMapping>(
				PSOS::Utility::MipMapping::NonPowerOfTwo(NonPowerOfTwo)
				| PSOS::Utility::MipMapping::Gamma.use(view.get_desc().as_texture().format.is_srgb())
				);
		}
		// How many times both sizes halve evenly.
		const uint AdditionalMips = std::countr_zero(DstWidth | DstHeight);
		uint32_t NumMips = 1 + (AdditionalMips > 3 ? 3 : AdditionalMips);

		if (TopMip + NumMips > maps)
			NumMips = maps - TopMip;

		// These are clamped to 1 after computing additional mips because clamped
		// dimensions should not limit us from downsampling multiple times.  (E.g.
		// 16x1 -> 8x1 -> 4x1 -> 2x1 -> 1x1.)
		if (DstWidth == 0)
			DstWidth = 1;

		if (DstHeight == 0)
			DstHeight = 1;

		Slots::Utility::MipMapping data;
		data.GetSrcMipLevel() = TopMip;
		data.GetNumMipLevels() = NumMips;
		data.GetTexelSize() = { 1.0f / DstWidth, 1.0f / DstHeight };
		{
			PROFILE(L"create_mip");
			for (uint32_t i = 0; i < NumMips; i++)
			{
				data.GetOutMip()[i] = view.create_mip(TopMip + 1 + i, compute_context.get_base()).rw_texture_2d;
			}
			data.GetSrcMip() = view.create_mip(TopMip, compute_context.get_base()).texture_2d;
		}
		compute_context.set(data);

		compute_context.dispatch(ivec2(DstWidth, DstHeight), ivec2(8, 8));

		//compute_context.get_base().transition_uav(view.resource.get());
		TopMip += NumMips;

	}
}


void MipMapGenerator::build_hiz_pyramid(HAL::ComputeContext& compute_context, HAL::Texture2DView view)
{
	PROFILE(L"build_hiz_pyramid");

	compute_context.set_signature(Layouts::DefaultLayout);
	compute_context.set_pipeline<PSOS::Utility::DownsampleDepthMip>();

	uint32_t maps = view.get_mip_count() - 1;
	auto size = view.get_size();

	// One dispatch per mip -- shallow enough (~6-7 mips) not to need
	// generate()'s 4-mips-per-dispatch batching.
	for (uint32_t mip = 0; mip < maps; mip++)
	{
		uint32_t DstWidth = uint32_t(size.x >> (mip + 1));
		uint32_t DstHeight = uint32_t(size.y >> (mip + 1));

		if (DstWidth == 0)
			DstWidth = 1;

		if (DstHeight == 0)
			DstHeight = 1;

		Slots::Utility::DownsampleDepthMip data;
		data.GetSrcMip() = view.create_mip(mip, compute_context.get_base()).texture_2d;
		data.GetDstMip() = view.create_mip(mip + 1, compute_context.get_base()).rw_texture_2d;
		compute_context.set(data);

		compute_context.dispatch(ivec2(DstWidth, DstHeight), ivec2(8, 8));
	}
}


void MipMapGenerator::downsample_depth(HAL::ComputeContext& compute_context, HAL::Texture::ptr tex, HAL::Texture::ptr& to)
{
	compute_context.set_pipeline<PSOS::Utility::DownsampleDepth>();

	Slots::Utility::DownsampleDepth data;
	data.GetSrcTex() = tex->texture_2d().texture_2d;
	data.GetTargetTex() = to->texture_2d().rw_texture_2d;
	compute_context.set(data);
	compute_context.dispatch(ivec2(tex->get_desc().as_texture().dimensions.x, tex->get_desc().as_texture().dimensions.y), ivec2(8, 8));

}

void MipMapGenerator::downsample_depth(HAL::ComputeContext& compute_context, HAL::Texture2DView& tex, HAL::Texture2DView& to) {
	compute_context.set_pipeline<PSOS::Utility::DownsampleDepth>();


	Slots::Utility::DownsampleDepth data;
	data.GetSrcTex() = tex.texture_2d;
	data.GetTargetTex() = to.rw_texture_2d;
compute_context.set(data);
	compute_context.dispatch(ivec2(tex.get_size()), ivec2(8, 8));

}

void MipMapGenerator::generate_quality(HAL::GraphicsContext& list, camera* cam, GBuffer& buffer,
	HAL::Texture2DView tempColor)
{

	PROFILE_GPU(L"generate_quality");
	list.set_signature(Layouts::DefaultLayout);

	list.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);
	list.set_viewport(tempColor.get_viewport());
	list.set_scissor(tempColor.get_scissor());


	{
		{
			Slots::Meshes::GBuffer gbuffer;
			buffer.SetTable(gbuffer);
			list.set(gbuffer);
		}
		list.set_pipeline<PSOS::Utility::QualityColor>();

		{
			RT::Frame::SingleColor rt;
			rt.GetColor() = tempColor.render_target;
			list.set_rtv(rt);
		}

		list.draw(4);
	}



	{

		Slots::Meshes::GBufferQuality quality;
		quality.GetRef() = tempColor.texture_2d;
		list.set(quality);

		list.set_pipeline<PSOS::Utility::QualityToStencil>();


		{
			RT::Frame::DepthOnly rt;
			rt.GetDepth() = buffer.quality.depth_stencil;
			list.set_rtv(rt,RTOptions::Default| RTOptions::ClearAll);
		}


		list.set_stencil_ref(1);
		list.draw(4);

		list.set_pipeline<PSOS::Utility::QualityToStencilREfl>();
		list.set_stencil_ref(2);
		list.draw(4);
	}
}



void MipMapGenerator::copy_texture_2d_slow(HAL::GraphicsContext& list, HAL::Texture::ptr to, HAL::Texture2DView from)
{
	auto hal_view = std::get<HAL::Views::RenderTarget>(to->texture_2d().render_target.get_resource_info().view);
	list.set_pipeline<PSOS::Utility::CopyTexture>(PSOS::Utility::CopyTexture::Format(hal_view.format));


	auto& view = to->texture_2d();

	list.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);
	list.set_viewport(view.get_viewport());
	list.set_scissor(view.get_scissor());

	Slots::Utility::CopyTexture data;
	data.GetSrcTex() = from.texture_2d;
	list.set(data);
	{
		RT::Frame::SingleColor rt;
		rt.GetColor() = view.render_target;
		list.set_rtv(rt);
	}

	list.draw(4);
}



void MipMapGenerator::render_texture_2d_slow(HAL::GraphicsContext& list, HAL::Texture2DView to, HAL::Texture2DView from)
{
	auto hal_view = std::get<HAL::Views::RenderTarget>(to.render_target.get_resource_info().view);
	list.set_pipeline<PSOS::Utility::CopyTexture>(PSOS::Utility::CopyTexture::Format(hal_view.format));
	list.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);

	Slots::Utility::CopyTexture data;
	data.GetSrcTex() = from.texture_2d;
list.set(data);
	{
		RT::Frame::SingleColor rt;
		rt.GetColor() = to.render_target;
		list.set_rtv(rt);
	}
	list.draw(4);
}



void MipMapGenerator::write_to_depth(HAL::GraphicsContext& list, HAL::Texture2DView from, HAL::Texture2DView to)
{
	list.set_pipeline<PSOS::Utility::RenderToDS>();
	Slots::Utility::CopyTexture data;
	data.GetSrcTex() = from.texture_2d;
list.set(data);

	list.set_viewport(to.get_viewport());
	list.set_scissor(to.get_scissor());

	{
		RT::Frame::DepthOnly rt;
		rt.GetDepth() = to.depth_stencil;
		list.set_rtv(rt);
	}

	list.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);
	list.draw(4);
	list.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::LIST);
}