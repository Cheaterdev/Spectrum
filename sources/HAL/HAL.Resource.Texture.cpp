module HAL:Resource.Texture;


import :HeapAllocators;
import :API.Device;
import :API.Resource;

import :TiledMemoryManager;
import :ResourceStates;
import :FrameManager;
import :CommandList;
import :Queue;

import Core;

SERIALIZE_IMPL(HAL::TextureResource)
{
	serialize_from_derived = true;
	SAVE_PARENT(Resource);
	serialize_from_derived = false;

	IF_LOAD()
	{
		Device& device = *cereal::get_user_data<universal_context>(ar).template get_context<Device*>();
		_init(device, desc, HeapType::DEFAULT, TextureLayout::COPY_QUEUE);
		set_name("TextureResource::deserializing ");

		// One combined blob per array slice (its full mip chain), not one
		// per subresource: a lone single-subresource DirectStorage request
		// for a BC tail mip below the 4x4 compression block trips D3D12
		// error #858 (see DirectStorageQueue::execute's
		// MULTIPLE_SUBRESOURCES_RANGE comment). Batching the whole mip
		// chain keeps DirectStorage on the "whole range" placement path.
		const uint array_size = desc.as_texture().array_size;
		load_subresources.resize(array_size);
		for (uint a = 0; a < array_size; a++)
		{
			ar& NVP(load_subresources[a]);
			if (!desc.is_virtual())
				Resource::write(load_subresources[a]);
		}

		// Strict promote (deferred): register this freshly-uploaded
		// texture so the UploadManager transitions it out of COMMON
		// into its canonical read state at the next frame-begin.
		if (!desc.is_virtual())
			device.register_promote(get_ptr());
	}
	else
	{
		const uint mip_levels = desc.as_texture().mip_levels;
		const uint array_size = desc.as_texture().array_size;
		for (uint a = 0; a < array_size; a++)
		{
			uint first_subresource = a * mip_levels;
			auto data = read_range(first_subresource, mip_levels);

			GPUBinaryData<false> binary(GPUBinaryData<false>::Texture{ first_subresource, mip_levels }, data, get_device());

			ar& NVP(binary);
		}
	}
}

namespace HAL
{

	std::vector<std::byte>  TextureResource::read(uint i)
	{
		std::vector<std::byte> data;

		auto list = (get_device().get_upload_list());
		std::future<bool> task;

		//ivec3 offset, ivec3 box, uint sub_resource, std::function<void(const char*, uint64, uint64, uint64)>
		task = list->get_copy().read_texture(this, i, [&data](std::span<std::byte> memory, TextureFootprint layout)
			{
				data.assign(memory.begin(), memory.end());

			});


		list->end();
		list->execute();
		task.wait();
		return data;
	}

	std::vector<std::byte> TextureResource::read_range(uint first_subresource, uint count)
	{
		auto range = get_device().get_texture_range_layout(get_desc(), first_subresource, count);
		std::vector<std::byte> data(range.total_size);

		auto list = (get_device().get_upload_list());
		std::vector<std::future<bool>> tasks;
		tasks.reserve(count);

		for (uint i = 0; i < count; i++)
		{
			const auto s = range.subresources[i];
			// The readback rows are the backend's copy layout (D3D12: this same footprint; Vulkan: tight rows), so
			// the rows are moved one by one into the file layout.
			tasks.push_back(list->get_copy().read_texture(this, first_subresource + i, [&data, s](std::span<std::byte> memory, TextureFootprint layout)
				{
					ASSERT(layout.rows_count == s.rows);
					for (uint z = 0; z < s.depth; z++)
						for (uint y = 0; y < s.rows; y++)
						{
							const uint64 src = uint64(z) * layout.slice_stride + uint64(y) * layout.row_stride;
							ASSERT(src + s.row_size <= memory.size());
							std::memcpy(data.data() + s.offset + z * s.slice_pitch + uint64(y) * s.row_pitch, memory.data() + src, s.row_size);
						}
				}));
		}

		list->end();
		list->execute();

		for (auto&& t : tasks)
			t.wait();

		return data;
	}

	void TextureResource::init() {}

	TextureResource::TextureResource(Device& device, const ResourceDesc& desc, HeapType heap_type, TextureLayout initial_layout, vec4 clear_value)
		: Resource(device, desc, heap_type, initial_layout, clear_value)
	{
		init();
	}

	TextureResource::TextureResource(Device& device, const ResourceDesc& desc, PlacementAddress handle, vec4 clear_value)
		: Resource(device, desc, handle, clear_value)
	{
		init();
	}

	TextureResource::TextureResource(Device& device, const ResourceDesc& desc, ResourceHandle handle, bool own)
		: Resource(device, desc, handle, own)
	{
		init();
	}

	TextureResource::TextureResource(Device& device, const API::NativeImportHandle& handle, TextureLayout initial_layout)
		: Resource(device, handle, initial_layout)
	{
		init();
	}

}


