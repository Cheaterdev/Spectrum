export module HAL:Resource.Buffer;

import :HeapAllocators;
import :Device;
import :API.Resource;

import :TiledMemoryManager;
import :ResourceStates;
import :Fence;
import :Resource;

import Core;


export{
	namespace HAL
	{

		class Buffer : public Resource
		{
			void init();
			std::vector<std::byte> read();
			std::vector<std::byte> read(uint64 offset, uint64 size);
			void write(std::vector<std::byte>&);

			// Where the buffer's contents sit in a file, as stored: the chunks it was loaded from, or the ones its last
			// save wrote. While the buffer has not been written since (stored_version), saving it copies those chunks
			// across instead of reading the buffer back from the GPU and compressing it again.
			struct StoredChunk
			{
				std::filesystem::path file;
				uint64 file_offset;         // of the stored bytes
				uint64 stored_size;
				uint64 uncompressed_size;
				uint64 offset;              // of the chunk in the buffer
				uint64 size;
			};
			std::vector<StoredChunk> stored_chunks;
			uint64 stored_version = 0;
			bool stored_chunks_usable(uint64 total) const;
		public:
			using ptr = std::shared_ptr<Buffer>;

			std::byte* buffer_data = nullptr;

			ResourceAddress gpu_address;
			Buffer() = default;

			Buffer(Device& device, const ResourceDesc& desc, HeapType heap_type);
			Buffer(Device& device, const ResourceDesc& desc, PlacementAddress handle);
			Buffer(Device& device, const ResourceDesc& desc, ResourceHandle handle, bool own = false);
			// TODO:: works only for buffer now
			uint64 get_size() const;

			std::span<std::byte> cpu_data() const;

			ResourceAddress get_resource_address() const;

			virtual ~Buffer();
		private:
			SERIALIZE_DECL();
		};


	}


}
