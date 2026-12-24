module HAL:Resource.Buffer;


import :HeapAllocators;
import :API.Device;
import :API.Resource;

import :TiledMemoryManager;
import :ResourceStates;
import :FrameManager;
import :CommandList;
import :Queue;

import Core;

SERIALIZE_IMPL(HAL::Buffer)
{
	serialize_from_derived = true;
	SAVE_PARENT(Resource);
	serialize_from_derived = false;

	IF_LOAD()
	{
		Device& device = *cereal::get_user_data<universal_context>(ar).template get_context<Device*>();
		_init(device, desc, HeapType::DEFAULT, TextureLayout::UNDEFINED);
		// Blobs follow until they cover the buffer; a file from before chunking holds one blob that already does.
		uint64 covered = 0;
		const uint64 total = desc.as_buffer().size_in_bytes;
		std::vector<StoredChunk> loaded;
		do
		{
			GPUBinaryData<true> binary;
			ar& NVP(binary);
			Resource::write(binary, false);
			if (const auto* range = std::get_if<GPUBinaryData<true>::Buffer>(&binary.desc))
				loaded.push_back({ binary.operation.path, binary.operation.file_offset, binary.operation.size, binary.uncompressed_size, range->offset, range->size });
			covered += binary.uncompressed_size;
		} while (covered < total);
		Resource::finish_writes();
		init();

		stored_chunks = std::move(loaded);
		stored_version = contents_version.load();
	}
	else
	{
		// One blob per chunk: a single GDeflate request for a whole big buffer (a 2000-part mesh asset is hundreds of MB)
		// decodes to all-zero on DirectStorage with no error, see DS_STAGING_BUFFER_SIZE in HAL.D3D12.Queue.cpp.
		constexpr uint64 chunk_size = 16 * 1024 * 1024;
		const uint64 total = desc.as_buffer().size_in_bytes;

		// Taken before the bytes are: a write recorded while this runs leaves the chunks noted below stale.
		const uint64 version = contents_version.load();
		FileDataStorage* const storage = FileDataStorage::writing();
		std::vector<StoredChunk> written;

		auto note = [&](const GPUBinaryData<false>& binary, uint64 offset, uint64 size)
		{
			if (storage && binary.operation.written_to_storage)
				written.push_back({ storage->get_path(), binary.operation.written_at, binary.operation.size, binary.uncompressed_size, offset, size });
		};

		if (stored_chunks_usable(total))
		{
			for (const StoredChunk& chunk : stored_chunks)
			{
				GPUBinaryData<false> binary(GPUBinaryData<false>::Buffer{ chunk.offset, chunk.size }, chunk.file, chunk.file_offset, chunk.stored_size, chunk.uncompressed_size);
				ar& NVP(binary);
				note(binary, chunk.offset, chunk.size);
			}
		}
		else
		{
			// A chunk at a time: read back, compressed (the codec uses every core for one chunk) and written
			// before the next is fetched, so the whole buffer is never in memory.
			uint64 offset = 0;
			do
			{
				const uint64 size = std::min(chunk_size, total - offset);
				auto data = read(offset, size);
				GPUBinaryData<false> binary(GPUBinaryData<false>::Buffer{ offset, size }, std::span<std::byte>(data.data(), data.size()), get_device());
				ar& NVP(binary);
				note(binary, offset, size);
				offset += size;
			} while (offset < total);
		}

		// The file just written holds the buffer only once the save has put it in place.
		if (storage && !written.empty())
			storage->on_commit([weak = weak_from_this(), written = std::move(written), version]() mutable
			{
				if (auto self = std::dynamic_pointer_cast<Buffer>(weak.lock()))
				{
					self->stored_chunks = std::move(written);
					self->stored_version = version;
				}
			});
	}
}

namespace HAL
{

	void Buffer::write(std::vector<std::byte>& data)
	{
		auto list = (get_device().get_upload_list());
		list->get_copy().update_buffer(this, 0, reinterpret_cast<const char*>(data.data()), data.size());
		list->end();
		list->execute();
	}

	std::vector<std::byte>  Buffer::read()
	{
		return read(0, get_size());
	}

	bool Buffer::stored_chunks_usable(uint64 total) const
	{
		// A buffer the CPU can write straight into (upload heap) changes without any command list seeing it.
		if (stored_chunks.empty() || heap_type != HeapType::DEFAULT || stored_version != contents_version.load())
			return false;

		uint64 covered = 0;
		for (const StoredChunk& chunk : stored_chunks)
		{
			std::error_code ec;
			const uint64 file_size = std::filesystem::file_size(chunk.file, ec);
			if (ec || chunk.file_offset + chunk.stored_size > file_size || chunk.offset != covered)
				return false;
			covered += chunk.size;
		}
		return covered == total;
	}

	std::vector<std::byte>  Buffer::read(uint64 offset, uint64 size)
	{
		std::vector<std::byte> data;

		auto list = (get_device().get_upload_list());
		std::future<bool> task;
		int t = 0;
		task = list->get_copy().read_buffer(this, offset, size, [&](std::span<std::byte> memory)
			{
				ASSERT(memory.size());
				data.assign(memory.begin(), memory.end());
				t = 1;
			});


		list->end();
		list->execute();
		task.wait();

		ASSERT(t == 1);
		ASSERT(data.size() > 0);
		return data;
	}

	void Buffer::init()
	{
		if (heap_type == HeapType::UPLOAD || heap_type == HeapType::READBACK)
		{
			ASSERT(buffer_data == nullptr);
			buffer_data = static_cast<std::byte*>(get_cpu_mapping());
		}

		gpu_address = ResourceAddress{ this, 0 };
	}

	Buffer::Buffer(Device& device, const ResourceDesc& desc, HeapType heap_type)
		: Resource(device, desc, heap_type, TextureLayout::UNDEFINED, vec4(0, 0, 0, 0))
	{
		init();
	}

	Buffer::Buffer(Device& device, const ResourceDesc& desc, PlacementAddress handle)
		: Resource(device, desc, handle)
	{
		init();
	}

	Buffer::Buffer(Device& device, const ResourceDesc& desc, ResourceHandle handle, bool own)
		: Resource(device, desc, handle, own)
	{
		init();
	}

	uint64 Buffer::get_size() const { return get_desc().as_buffer().size_in_bytes; }
	ResourceAddress Buffer::get_resource_address() const { return gpu_address; }

}


