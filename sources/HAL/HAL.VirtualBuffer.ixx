export module HAL:VirtualBuffer;

import :Concepts;
import :Types;
import :Debug;
import :TiledMemoryManager;
import :ResourceViews;
import Core;

export
{
	constexpr bool use_virtual = !HAL::Debug::run_for_pix;

	namespace HAL
	{
		// The buffer's calls into CommandList, which is too slow to compile to wait for here.
		void update_tilings(CommandList& list, UpdateTilingInfo&& info);

		// Writes waiting for the next prepare(), as plain bytes so that no code is generated per element type.
		class BufferUploads
		{
			struct Write;
			std::vector<Write> writes;

		public:
			BufferUploads();
			~BufferUploads();

			// Offsets and sizes are in bytes.
			void add_copy(uint64 offset, const void* data, size_t size);
			void add(uint64 offset, const void* data, size_t size, std::shared_ptr<const void> owner);
			void flush(CommandList& list, Resource* resource, uint64 base_offset);
		};

		template<class Type, class AllocatorType = block_allocator, class T = Underlying<Type>>
		class VirtualGPUBuffer : protected data_allocator<T, AllocatorType>
		{

			using Base = data_allocator<T, AllocatorType>;
			std::mutex m;

			BufferUploads uploads;

			UpdateTilingInfo updates;

		public:
			using Handle = ::typed_handle<T>;
			StructuredBufferView<Type>buffer;
			using ptr = std::shared_ptr<VirtualGPUBuffer<Type, AllocatorType>>;



			// The member functions are defined outside the class so that `extern template` works, see events::event.
			virtual	std::span<T> acquire(size_t offset, size_t size) override;
			virtual	void write(size_t offset, std::vector<T>& v)  override;

			// Overloads of the above that skip a copy of the caller's vector (the one above must keep its signature:
			// data_allocator declares it). The span form copies once, from wherever it points (a stack value is fine).
			void write(size_t offset, std::span<const T> v);
			void write(size_t offset, std::vector<T>&& v);

			Handle allocate(size_t n);
			void allocate(Handle& result, size_t n);

			void reserve(CommandList& list, size_t offset);
			void free(Handle& h) override;
			uint64 max_size();

		/*	void debug_print(CommandList& list)
			{

				list.get_copy().read_buffer(buffer->resource.get(), 0, sizeof(T) * 16, [this](std::span<std::byte> memory)
					{
						Log::get() << "debug_print" << Log::endl;
						auto result = reinterpret_cast<const T*>(memory.data());

						for (int i = 0; i < 16; i++)
							Log::get() << result[i] << Log::endl;
					});
			}*/

			void prepare(std::shared_ptr<CommandList>& list);
			VirtualGPUBuffer(Device& device, size_t max_size, CounterType count_type = CounterType::None, HAL::ResFlags flags = HAL::ResFlags::ShaderResource);
		};

		template<class Type, class AllocatorType, class T>
		std::span<T> VirtualGPUBuffer<Type, AllocatorType, T>::acquire(size_t offset, size_t size)
		{
			ASSERT(false);
			return {};
		}

		template<class Type, class AllocatorType, class T>
		void VirtualGPUBuffer<Type, AllocatorType, T>::write(size_t offset, std::vector<T>& v)
		{
			std::lock_guard<std::mutex> g(m);
			uploads.add_copy(offset * sizeof(T), v.data(), v.size() * sizeof(T));
		}

		template<class Type, class AllocatorType, class T>
		void VirtualGPUBuffer<Type, AllocatorType, T>::write(size_t offset, std::span<const T> v)
		{
			std::lock_guard<std::mutex> g(m);
			uploads.add_copy(offset * sizeof(T), v.data(), v.size_bytes());
		}

		template<class Type, class AllocatorType, class T>
		void VirtualGPUBuffer<Type, AllocatorType, T>::write(size_t offset, std::vector<T>&& v)
		{
			auto data = std::make_shared<const std::vector<T>>(std::move(v));

			std::lock_guard<std::mutex> g(m);
			uploads.add(offset * sizeof(T), data->data(), data->size() * sizeof(T), data);
		}

		template<class Type, class AllocatorType, class T>
		auto VirtualGPUBuffer<Type, AllocatorType, T>::allocate(size_t n) -> Handle
		{
			std::lock_guard<std::mutex> g(m);
			Handle result = Base::allocate(n);

			if constexpr (use_virtual)	buffer.resource->get_tiled_manager().map_buffer_part(updates, result.get_offset() * sizeof(T), n * sizeof(T));
			return result;
		}

		template<class Type, class AllocatorType, class T>
		void VirtualGPUBuffer<Type, AllocatorType, T>::allocate(Handle& result, size_t n)
		{
			std::lock_guard<std::mutex> g(m);

			if (result) Base::free(result);   // not result.free(): that comes back to free() above, which locks m again
			result = Base::allocate(n);
			if constexpr (use_virtual) buffer.resource->get_tiled_manager().map_buffer_part(updates, result.get_offset() * sizeof(T), n * sizeof(T));
		}

		template<class Type, class AllocatorType, class T>
		void VirtualGPUBuffer<Type, AllocatorType, T>::reserve(CommandList& list, size_t offset)
		{
			std::lock_guard<std::mutex> g(m);
			if constexpr (use_virtual)
			{
				buffer.resource->get_tiled_manager().map_buffer_part(updates, 0, offset * sizeof(T));
				updates.resource = buffer.resource.get();
				update_tilings(list, std::move(updates));
			}
		}

		template<class Type, class AllocatorType, class T>
		void VirtualGPUBuffer<Type, AllocatorType, T>::free(Handle& h)
		{
			std::lock_guard<std::mutex> g(m);
			Base::free(h);
		}

		template<class Type, class AllocatorType, class T>
		uint64 VirtualGPUBuffer<Type, AllocatorType, T>::max_size()
		{
			return Base::get_max_usage();
		}

		template<class Type, class AllocatorType, class T>
		void VirtualGPUBuffer<Type, AllocatorType, T>::prepare(std::shared_ptr<CommandList>& list)
		{
			std::lock_guard<std::mutex> g(m);

			if constexpr (use_virtual)
			{
				updates.resource = buffer.resource.get();
				update_tilings(*list, std::move(updates));
			}
			uploads.flush(*list, buffer.resource.get(), buffer.desc.offset + buffer.get_data_offset() * sizeof(T));
		}

		template<class Type, class AllocatorType, class T>
		VirtualGPUBuffer<Type, AllocatorType, T>::VirtualGPUBuffer(Device& device, size_t max_size, CounterType count_type, HAL::ResFlags flags) :Base(max_size)
		{
			if constexpr (use_virtual)
				buffer = StructuredBufferView<Type>(device, uint(max_size), count_type, flags, HeapType::RESERVED); // TODO uint size_t

			else
				buffer = StructuredBufferView<Type>(device, std::min(256_mb, max_size), count_type, flags, HeapType::DEFAULT);

		/*	if constexpr (use_virtual)
			if(count_type!= CounterType::None)
			{
				buffer.resource->get_tiled_manager().map_buffer_part(updates, 0, 4);
			}*/
			// buffer = std::make_shared<HAL::StructureBuffer<T>>(max_size, CounterType::None, D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_NONE, DefaultAllocator::get());
		}

		extern template class VirtualGPUBuffer<uint>;


	}

}