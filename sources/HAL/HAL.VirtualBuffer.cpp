module HAL:VirtualBuffer;

import Core;
import :CommandList;

template class HAL::virtual_gpu_buffer<uint>;

namespace HAL
{
	void update_tilings(CommandList& list, update_tiling_info&& info)
	{
		list.update_tilings(std::move(info));
	}

	struct buffer_uploads::write
	{
		uint64 offset;
		std::span<const std::byte> bytes;
		std::shared_ptr<const void> owner;
	};

	buffer_uploads::buffer_uploads() = default;
	buffer_uploads::~buffer_uploads() = default;

	void buffer_uploads::add_copy(uint64 offset, const void* data, size_t size)
	{
		auto bytes = static_cast<const std::byte*>(data);
		auto copy = std::make_shared<const std::vector<std::byte>>(bytes, bytes + size);
		add(offset, copy->data(), size, copy);
	}

	void buffer_uploads::add(uint64 offset, const void* data, size_t size, std::shared_ptr<const void> owner)
	{
		writes.push_back({ offset, { static_cast<const std::byte*>(data), size }, std::move(owner) });
	}

	void buffer_uploads::flush(CommandList& list, Resource* resource, uint64 base_offset)
	{
		if (writes.empty())
			return;

		std::vector<BufferWrite> batch;
		batch.reserve(writes.size());
		for (auto& w : writes)
			batch.push_back({ base_offset + w.offset, w.bytes });
		list.get_copy().update_buffer_batch(resource, batch);

		writes.clear();
	}
}
