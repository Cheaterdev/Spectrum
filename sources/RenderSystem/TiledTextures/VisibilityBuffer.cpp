
module Graphics:VisibilityBuffer;
import RenderSystem;


import HAL;

VisibilityBuffer::VisibilityBuffer(uint3 sizes) :sizes(sizes)
{
	auto desc = HAL::ResourceDesc::tex3d(HAL::Format::R8_UINT, { sizes.x, sizes.y, sizes.z }, 1, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess/*, D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE*/);

	buffer = std::make_shared<HAL::Texture>(RenderSystem::get().get_device(), desc);
	buffer->resource->set_name("VisibilityBuffer::buffer");

	load_tiles_buffer = HAL::StructuredBufferView<uint4>(RenderSystem::get().get_device(), sizes.x * sizes.y * sizes.z, HAL::CounterType::HelpBuffer, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);
}
/*
void VisibilityBuffer::wait_for_results()
{
	if (waiter.valid())
		waiter.get();
}
*/


std::future<VisibilityUpdate> VisibilityBuffer::update(HAL::CommandList::ptr& list)
{


	auto promise = std::make_shared<std::promise<VisibilityUpdate>>();
	auto future = promise->get_future();
	auto& compute = list->get_compute();
	auto& copy = list->get_copy();

	struct Info
	{
		uint size;
	};

	list->get_compute().clear_counter(load_tiles_buffer);


	{
		Slots::GI::Voxel::VoxelVisibility data;

		data.GetVisibility() = buffer->resource->create_view<HAL::Texture3DView>(*list);
		data.GetVisible_tiles() = load_tiles_buffer;
		compute.set(data);
	}

	compute.set_pipeline<PSOS::GI::Voxel::VoxelVisibility>();
	compute.dispatch(ivec3(sizes));


	auto info = std::make_shared<Info>();
	copy.read_counter(load_tiles_buffer, [this, info](uint size)
	{
		info->size = size;
	});


	copy.read<uint4>(load_tiles_buffer, 0, sizes.x * sizes.y * sizes.z, [this, info, promise](std::span<uint4> tiles)
		{
			PROFILE(L"Read Tiles");

			VisibilityUpdate update;

			for (uint i = 0; i < info->size; i++)
				update.tiles_to_load.emplace_back(tiles[i].xyz);

			promise->set_value(update);
		});


	list->clear_uav(buffer->texture_3d().mips[0].rw_texture_3d);

	return future;
}

void VisibilityBufferUniversal::process_tile_readback(uint3 pos, char level)
{
	PROFILE(L"process_tile_readback");
	on_process(pos, level);
}
