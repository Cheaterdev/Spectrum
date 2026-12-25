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

	for (uint32_t top_mip = 0; top_mip < maps;)
	{
		uint32_t src_width = uint32_t(size.x >> top_mip);
		uint32_t src_height = uint32_t(size.y >> top_mip);
		uint32_t dst_width = src_width >> 1;
		uint32_t dst_height = src_height >> 1;
		uint32_t non_power_of_two = (src_width & 1) | (src_height & 1) << 1;

		{
			PROFILE(L"set_pipeline");

			compute_context.set_pipeline<PSOS::Utility::MipMapping>(
				PSOS::Utility::MipMapping::NonPowerOfTwo(non_power_of_two)
				| PSOS::Utility::MipMapping::Gamma.use(desc.format.is_srgb())
				| PSOS::Utility::MipMapping::Slices.use(true)
				);
		}

		// How many times both sizes halve evenly.
		const uint additional_mips = std::countr_zero(dst_width | dst_height);
		uint32_t num_mips = 1 + (additional_mips > 3 ? 3 : additional_mips);

		if (top_mip + num_mips > maps)
			num_mips = maps - top_mip;

		if (dst_width == 0)
			dst_width = 1;

		if (dst_height == 0)
			dst_height = 1;

		// Value-initialised: the 2D fields and the unused array mips stay zero.
		Slots::Utility::MipMapping data{};
		data.GetSrcMipLevel() = top_mip;
		data.GetNumMipLevels() = num_mips;
		data.GetTexelSize() = { 1.0f / dst_width, 1.0f / dst_height };
		{
			PROFILE(L"create_mip");
			for (uint32_t i = 0; i < num_mips; i++)
			{
				data.GetOutMipArray()[i] = slice_span(top_mip + 1 + i).rw_texture_2d_array;
			}
			data.GetSrcMipArray() = slice_span(top_mip).texture_2d_array;
		}
		compute_context.set(data);

		compute_context.dispatch(ivec3(dst_width, dst_height, slices), ivec3(8, 8, 1));

		top_mip += num_mips;
	}
}

void MipMapGenerator::generate(HAL::ComputeContext& compute_context, HAL::Texture2DView  view)
{
	//return;
	PROFILE(L"MipMapGenerator");

	compute_context.set_signature(Layouts::DefaultLayout);
	uint32_t maps = view.get_mip_count() - 1;
	auto size = view.get_size();

	for (uint32_t top_mip = 0; top_mip < maps;)
	{

		uint32_t src_width = uint32_t(size.x >> top_mip);
		uint32_t src_height = uint32_t(size.y >> top_mip);
		uint32_t dst_width = src_width >> 1;
		uint32_t dst_height = src_height >> 1;
		uint32_t non_power_of_two = (src_width & 1) | (src_height & 1) << 1;

		{
			PROFILE(L"set_pipeline");

			compute_context.set_pipeline<PSOS::Utility::MipMapping>(
				PSOS::Utility::MipMapping::NonPowerOfTwo(non_power_of_two)
				| PSOS::Utility::MipMapping::Gamma.use(view.get_desc().as_texture().format.is_srgb())
				);
		}
		// How many times both sizes halve evenly.
		const uint additional_mips = std::countr_zero(dst_width | dst_height);
		uint32_t num_mips = 1 + (additional_mips > 3 ? 3 : additional_mips);

		if (top_mip + num_mips > maps)
			num_mips = maps - top_mip;

		// These are clamped to 1 after computing additional mips because clamped
		// dimensions should not limit us from downsampling multiple times.  (E.g.
		// 16x1 -> 8x1 -> 4x1 -> 2x1 -> 1x1.)
		if (dst_width == 0)
			dst_width = 1;

		if (dst_height == 0)
			dst_height = 1;

		Slots::Utility::MipMapping data;
		data.GetSrcMipLevel() = top_mip;
		data.GetNumMipLevels() = num_mips;
		data.GetTexelSize() = { 1.0f / dst_width, 1.0f / dst_height };
		{
			PROFILE(L"create_mip");
			for (uint32_t i = 0; i < num_mips; i++)
			{
				data.GetOutMip()[i] = view.create_mip(top_mip + 1 + i, compute_context.get_base()).rw_texture_2d;
			}
			data.GetSrcMip() = view.create_mip(top_mip, compute_context.get_base()).texture_2d;
		}
		compute_context.set(data);

		compute_context.dispatch(ivec2(dst_width, dst_height), ivec2(8, 8));

		//compute_context.get_base().transition_uav(view.resource.get());
		top_mip += num_mips;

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
		uint32_t dst_width = uint32_t(size.x >> (mip + 1));
		uint32_t dst_height = uint32_t(size.y >> (mip + 1));

		if (dst_width == 0)
			dst_width = 1;

		if (dst_height == 0)
			dst_height = 1;

		Slots::Utility::DownsampleDepthMip data;
		data.GetSrcMip() = view.create_mip(mip, compute_context.get_base()).texture_2d;
		data.GetDstMip() = view.create_mip(mip + 1, compute_context.get_base()).rw_texture_2d;
		compute_context.set(data);

		compute_context.dispatch(ivec2(dst_width, dst_height), ivec2(8, 8));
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

void MipMapGenerator::generate_quality(HAL::GraphicsContext& list, Camera* cam, GBuffer& buffer,
	HAL::Texture2DView temp_color)
{

	PROFILE_GPU(L"generate_quality");
	list.set_signature(Layouts::DefaultLayout);

	list.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);
	list.set_viewport(temp_color.get_viewport());
	list.set_scissor(temp_color.get_scissor());


	{
		{
			Slots::Meshes::GBuffer gbuffer;
			buffer.set_table(gbuffer);
			list.set(gbuffer);
		}
		list.set_pipeline<PSOS::Utility::QualityColor>();

		{
			RT::Frame::SingleColor rt;
			rt.GetColor() = temp_color.render_target;
			list.set_rtv(rt);
		}

		list.draw(4);
	}



	{

		Slots::Meshes::GBufferQuality quality;
		quality.GetRef() = temp_color.texture_2d;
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