module Graphics:GPUTilesBuffer;
import RenderSystem;


void GPUTilesBuffer::set_size(ivec3 size, ivec3 shape)
{
	this->shape = shape;

	tile_positions.resize(size, -1);
	buffer = HAL::StructuredBufferView<ivec3>(RenderSystem::get().get_device(), size.x * size.y * size.z);
	dispatch_buffer = HAL::StructuredBufferView<DispatchArguments>(RenderSystem::get().get_device(), 1, HAL::CounterType::None, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);

	// The indirect dispatch runs every frame, also before any tile has loaded: its arguments must start as an empty
	// dispatch, not whatever the allocation held (a reused one held a huge count, and the GPU never finished).
	DispatchArguments none{ 0, 1, 1 };
	auto list = RenderSystem::get().get_device().get_upload_list();
	list->get_copy().update(dispatch_buffer, 0, std::span{ &none, 1 });
	list->execute_and_wait();
}

void GPUTilesBuffer::clear()
{
	std::lock_guard<std::mutex> g(m);
	tiles_updated = true;
	used_tiles.clear();
	tile_positions.fill(-1);
}

uint32_t GPUTilesBuffer::size()
{
	std::lock_guard<std::mutex> g(m);
	return (uint32_t)used_tiles.size();
}

void GPUTilesBuffer::insert(ivec3 pos)
{
	std::lock_guard<std::mutex> g(m);
	int tile_pos = tile_positions[pos];
	if (tile_pos == -1)
	{
		used_tiles.emplace_back(pos);
		tiles_updated = true;
		tile_positions[pos] = static_cast<int>(used_tiles.size() - 1);
	}
}

void GPUTilesBuffer::erase(ivec3 pos)
{
	std::lock_guard<std::mutex> g(m);
	int tile_pos = tile_positions[pos];
	if (tile_pos != -1)
	{
		used_tiles[tile_pos] = used_tiles.back();
		tile_positions[used_tiles[tile_pos]] = tile_pos;
		used_tiles.resize(used_tiles.size() - 1);
		tile_positions[pos] = -1;
		tiles_updated = true;
	}
}

void GPUTilesBuffer::update(HAL::CommandList::ptr list)
{
	std::lock_guard<std::mutex> g(m);
	if (tiles_updated) {
		// An emptied list writes an empty dispatch too: the old count would run over tiles no longer in the list.
		if (!used_tiles.empty())
			list->get_copy().update(buffer, 0, used_tiles);
		DispatchArguments args;

		args.thread_group_count_x = static_cast<uint>(used_tiles.size() * shape.x / 4);
		args.thread_group_count_y = shape.y / 4;
		args.thread_group_count_z = shape.z / 4;

		list->get_copy().update(dispatch_buffer, 0, std::span{&args, 1});
	}
	tiles_updated = false;
}
