module Graphics:Texture;
import RenderSystem;

import HAL;

SERIALIZE_IMPL(HAL::TextureHeader)
{
	ar& NVP(name)& NVP(force_srgb)& NVP(mips);
}

// Texture headers are also printed to the log.
SERIALIZE_INSTANTIATE(SimpleLogArchive, HAL::TextureHeader)

SERIALIZE_IMPL(HAL::Texture)
{
	IF_LOAD()
		cereal::get_user_data<universal_context>(ar).template get_context<Device*>() = &RenderSystem::get().get_device();

	ar& NVP(resource);

	IF_LOAD()
	{
		init();
		resource->set_name(header.name.string());
	}
}

namespace HAL
{

	void Texture::init()
	{
		if (resource)
		{
			auto& frame = resource->get_device().get_static_gpu_data();
			auto desc = get_desc().as_texture();
			if (desc.array_size == 6)
				cube_view = CubeView(resource, frame);

			/*		if (desc.ArraySize % 6 == 0)
						array_cubemap_view = std::make_shared<CubemapArrayView>(this);*/


						/*		if (desc.ArraySize > 1)
									array_2d_view = std::make_shared<Array2DView>(this);*/

			if (desc.is_3d())
				texture_3d_view = Texture3DView(resource, frame);
			else
				texture_2d_view = Texture2DView(resource, frame);

			if (desc.is_2d() && resource->get_tiled_manager().is_tiled() && !check(get_desc().flags & HAL::ResFlags::NoSamplerFeedback))
			feedback = std::make_shared<HAL::TextureResource>(resource->get_device(), ResourceDesc::feedback(resource.get()), HeapType::DEFAULT);
		}
	}

	ivec3 Texture::get_size(int mip)
	{
		auto& desc = get_desc().as_texture();
		return uint3::max(uint3(1, 1, 1), desc.dimensions / (1 << mip));
	}

	bool Texture::is_rt()
	{
		return check(get_desc().flags & HAL::ResFlags::RenderTarget);
	}

	const Texture::ptr Texture::null(new Texture(nullptr));

	TextureHeader::TextureHeader(std::filesystem::path name, bool force_srgb /*= false*/, bool mips /*= true*/)
	{
		this->name = name;
		this->force_srgb = force_srgb;
		this->mips = mips;
	}


	Texture::Texture()
	{
	}
	Texture::Texture(void*)
	{
		init();
	}

	Texture::Texture(Device& device, HAL::ResourceDesc desc, TextureLayout initial_layout, vec4 clear_value)
	{
		this->device = &device;

		resource = std::make_shared<HAL::TextureResource>(device, desc, desc.is_virtual()?HeapType::RESERVED:HeapType::DEFAULT,  initial_layout, clear_value);
		init();
	}

	TextureData::ptr Texture::get_data() const
	{
		auto desc = get_desc().as_texture();

		// Not the copy queue: a texture rests in its shader-resource layout, which that queue cannot take it out of.
		auto list = (resource->get_device().get_queue(CommandListType::DIRECT)->get_free_list());
		list->begin(L"Texture Readback");

		desc.format = desc.format.to_typeless();

		auto dims = uint3::max(desc.dimensions, uint3{ 1,1,1 });
		TextureData::ptr p_data(new TextureData(desc.array_size, desc.mip_levels, dims.x, dims.y, dims.z, desc.format));
		auto& data = *p_data;
		std::vector<std::future<bool>> tasks;

		for (unsigned int a = 0; a < desc.array_size; a++)
			for (unsigned int m = 0; m < desc.mip_levels; m++)
			{
				int i = HAL::calc_subresource(m, a, 0, desc.mip_levels, desc.array_size);
				tasks.emplace_back(list->get_copy().read_texture(resource, ivec3(0, 0, 0), { data.array[a]->mips[m]->width, data.array[a]->mips[m]->height, data.array[a]->mips[m]->depth }, i, [&data, a, m](std::span<std::byte> memory,TextureFootprint layout)
					{
						auto& mip = *data.array[a]->mips[m];

						using Strided = std::layout_stride;
						const std::dextents<size_t, 3> extents(mip.depth, mip.num_rows, mip.width_stride);
						std::mdspan dst(mip.data.data(), Strided::mapping(extents, std::array<size_t, 3>{ mip.slice_stride, mip.width_stride, 1 }));
						std::mdspan src(reinterpret_cast<const unsigned char*>(memory.data()), Strided::mapping(extents, std::array<size_t, 3>{ layout.slice_stride, layout.row_stride, 1 }));

						for (size_t z = 0; z < extents.extent(0); z++)
							for (size_t w = 0; w < extents.extent(1); w++)
								std::copy_n(&src[z, w, 0], extents.extent(2), &dst[z, w, 0]);
					}));
			}


		list->execute();

		for (auto&& t : tasks)
			t.wait();

		return p_data;
	}


	void Texture::upload_data(TextureData::ptr dat)
	{

		auto& data = *dat;
		data.format = data.format.to_typeless();
		HAL::ResourceDesc desc;

		if (data.depth > 1)
			desc = HAL::ResourceDesc::tex3d(data.format, { data.width, data.height, data.depth }, data.mip_maps);
		else
			desc = HAL::ResourceDesc::tex2d(data.format, { data.width, data.height }, data.array_size, data.mip_maps);

		desc.flags |= HAL::ResFlags::Immutable;
		ASSERT(device);
		resource = std::make_shared<HAL::TextureResource>(*device, desc,  desc.is_virtual()?HeapType::RESERVED:HeapType::DEFAULT, TextureLayout::COPY_DEST);

		auto list = (device->get_upload_list());

		if (data.array_size * data.mip_maps)
		{

			for (unsigned int a = 0; a < data.array_size; a++)
				for (unsigned int m = 0; m < data.mip_maps; m++)
				{
					const int i = HAL::calc_subresource(m, a, 0, data.mip_maps, data.array_size);

					list->get_copy().update_texture(resource, { 0, 0, 0 }, { data.array[a]->mips[m]->width, data.array[a]->mips[m]->height, data.array[a]->mips[m]->depth }, i, reinterpret_cast<const char*>(data.array[a]->mips[m]->data.data()), data.array[a]->mips[m]->width_stride, data.array[a]->mips[m]->slice_stride);
				}
		}

		// No explicit transition out of COPY_DEST: update_texture above already
		// recorded a usage, so the resource is in this list's used_resources and
		// the group's return-to-rest leaves it at its resting layout.

		list->execute_and_wait();
		init();
	}
	Texture::ptr Texture::compress()
	{
		auto data = TextureData::compress(get_data());

		if (!data) return nullptr;

		auto desc = get_desc().as_texture();
		desc.format = data->format;
		desc.mip_levels = data->mip_maps;
		desc.dimensions = uint3(data->width, data->height, 0);

		return create(resource->get_device(), data);
	}

	Texture::ptr Texture::load_native(const TextureHeader& header, ResourceFileDepender& depender)
	{
		return load_native(RenderSystem::get().get_device(), header, depender);
	}

	Texture::ptr Texture::load_native(Device& device, const TextureHeader& header, ResourceFileDepender& depender)
	{
		auto file = FileSystem::get().get_file(header.name);

		if (file)
		{
			depender.add_depend(file);
			int flags = 0;

			if (header.force_srgb) flags |= TextureData::LoadFlags::MakeLinear;

			if (header.mips) flags |= TextureData::LoadFlags::GenerateMips;

			auto tex_data = TextureData::load_texture(file, flags);

			if (!tex_data)
				return nullptr;

			return create(device, tex_data);
		}

		return nullptr;
	}

	 Texture::ptr Texture::create(Device& device, HAL::TextureData::ptr& tex_data)
	{
		HAL::ResourceDesc desc;

		if (tex_data->depth > 1)
			desc = HAL::ResourceDesc::tex3d(tex_data->format, { tex_data->width, tex_data->height, tex_data->depth }, tex_data->mip_maps);
		else
			desc = HAL::ResourceDesc::tex2d(tex_data->format, { tex_data->width, tex_data->height }, tex_data->array_size, tex_data->mip_maps);
		desc.flags |= HAL::ResFlags::Immutable;
		auto texture = std::make_shared<Texture>(device, desc,  TextureLayout::COPY_DEST);


		texture->upload_data(tex_data);

		return texture;
	}

	const ResourceDesc& Texture::get_desc() const { return resource->get_desc(); }
	Texture2DView& Texture::texture_2d() { return texture_2d_view; }

	Texture2DView& Texture::texture_2d_srgb()
	{
		if (!texture_2d_view_srgb.resource)
		{
			auto& frame = resource->get_device().get_static_gpu_data();
			auto desc = get_desc().as_texture();
			texture_2d_view_srgb = Texture2DView(resource, frame,
				{0, desc.mip_levels, 0, desc.array_size, desc.format.to_srgb()});
		}

		return texture_2d_view_srgb;
	}

	Texture3DView& Texture::texture_3d() { return texture_3d_view; }
	CubeView& Texture::cube() { return cube_view; }

}
