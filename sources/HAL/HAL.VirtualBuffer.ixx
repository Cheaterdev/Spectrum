export module HAL:VirtualBuffer;

import :Concepts;
import :Types;
import :Debug;
import :TiledMemoryManager;
import :ResourceViews;
import Core;

export
{
	constexpr bool use_virtual = !HAL::Debug::RunForPix;

	namespace HAL
	{
		// The buffer's calls into CommandList, which is too slow to compile to wait for here.
		void update_tilings(CommandList& list, update_tiling_info&& info);

		// Writes waiting for the next prepare(), as plain bytes so that no code is generated per element type.
		class buffer_uploads
		{
			struct write;
			std::vector<write> writes;

		public:
			buffer_uploads();
			~buffer_uploads();

			// Offsets and sizes are in bytes.
			void add_copy(uint64 offset, const void* data, size_t size);
			void add(uint64 offset, const void* data, size_t size, std::shared_ptr<const void> owner);
			void flush(CommandList& list, Resource* resource, uint64 base_offset);
		};

		template<class Type, class AllocatorType = CommonAllocator, class T = Underlying<Type>>
		class virtual_gpu_buffer : protected DataAllocator<T, AllocatorType>
		{

			using Base = DataAllocator<T, AllocatorType>;
			std::mutex m;
			//		CommonAllocator allocator;

			buffer_uploads uploads;

			update_tiling_info updates;

		public:
			using Handle = ::TypedHandle<T>;
			StructuredBufferView<Type>buffer;
			using ptr = std::shared_ptr<virtual_gpu_buffer<Type, AllocatorType>>;



			// The member functions are defined outside the class so that `extern template` works, see Events::Event.
			virtual	std::span<T> aquire(size_t offset, size_t size) override;
			virtual	void write(size_t offset, std::vector<T>& v)  override;

			// Overloads of the above that skip a copy of the caller's vector (the one above must keep its signature:
			// DataAllocator declares it). The span form copies once, from wherever it points (a stack value is fine).
			void write(size_t offset, std::span<const T> v);
			void write(size_t offset, std::vector<T>&& v);

			Handle allocate(size_t n);
			void allocate(Handle& result, size_t n);

			void reserve(CommandList& list, size_t offset);
			void free(Handle& h);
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
			virtual_gpu_buffer(Device& device, size_t max_size, counterType countType = counterType::NONE, HAL::ResFlags flags = HAL::ResFlags::ShaderResource);
		};

		template<class Type, class AllocatorType, class T>
		std::span<T> virtual_gpu_buffer<Type, AllocatorType, T>::aquire(size_t offset, size_t size)
		{
			ASSERT(false);
			return {};
		}

		template<class Type, class AllocatorType, class T>
		void virtual_gpu_buffer<Type, AllocatorType, T>::write(size_t offset, std::vector<T>& v)
		{
			std::lock_guard<std::mutex> g(m);
			uploads.add_copy(offset * sizeof(T), v.data(), v.size() * sizeof(T));
		}

		template<class Type, class AllocatorType, class T>
		void virtual_gpu_buffer<Type, AllocatorType, T>::write(size_t offset, std::span<const T> v)
		{
			std::lock_guard<std::mutex> g(m);
			uploads.add_copy(offset * sizeof(T), v.data(), v.size_bytes());
		}

		template<class Type, class AllocatorType, class T>
		void virtual_gpu_buffer<Type, AllocatorType, T>::write(size_t offset, std::vector<T>&& v)
		{
			auto data = std::make_shared<const std::vector<T>>(std::move(v));

			std::lock_guard<std::mutex> g(m);
			uploads.add(offset * sizeof(T), data->data(), data->size() * sizeof(T), data);
		}

		template<class Type, class AllocatorType, class T>
		auto virtual_gpu_buffer<Type, AllocatorType, T>::allocate(size_t n) -> Handle
		{
			std::lock_guard<std::mutex> g(m);
			Handle result = Base::Allocate(n);

			if constexpr (use_virtual)	buffer.resource->get_tiled_manager().map_buffer_part(updates, result.get_offset() * sizeof(T), n * sizeof(T));
			return result;
		}

		template<class Type, class AllocatorType, class T>
		void virtual_gpu_buffer<Type, AllocatorType, T>::allocate(Handle& result, size_t n)
		{
			std::lock_guard<std::mutex> g(m);

			result.Free();
			result = Base::Allocate(n);
			if constexpr (use_virtual) buffer.resource->get_tiled_manager().map_buffer_part(updates, result.get_offset() * sizeof(T), n * sizeof(T));
		}

		template<class Type, class AllocatorType, class T>
		void virtual_gpu_buffer<Type, AllocatorType, T>::reserve(CommandList& list, size_t offset)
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
		void virtual_gpu_buffer<Type, AllocatorType, T>::free(Handle& h)
		{
			std::lock_guard<std::mutex> g(m);
			Base::Free(h);
		}

		template<class Type, class AllocatorType, class T>
		uint64 virtual_gpu_buffer<Type, AllocatorType, T>::max_size()
		{
			return Base::get_max_usage();
		}

		template<class Type, class AllocatorType, class T>
		void virtual_gpu_buffer<Type, AllocatorType, T>::prepare(std::shared_ptr<CommandList>& list)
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
		virtual_gpu_buffer<Type, AllocatorType, T>::virtual_gpu_buffer(Device& device, size_t max_size, counterType countType, HAL::ResFlags flags) :Base(max_size)
		{
			if constexpr (use_virtual)
				buffer = StructuredBufferView<Type>(device, uint(max_size), countType, flags, HeapType::RESERVED); // TODO uint size_t

			else
				buffer = StructuredBufferView<Type>(device, std::min(256_mb, max_size), countType, flags, HeapType::DEFAULT);

		/*	if constexpr (use_virtual)
			if(countType!= counterType::NONE)
			{
				buffer.resource->get_tiled_manager().map_buffer_part(updates, 0, 4);
			}*/
			// buffer = std::make_shared<HAL::StructureBuffer<T>>(max_size, counterType::NONE, D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_NONE, DefaultAllocator::get());
		}

		extern template class virtual_gpu_buffer<uint>;


	}

}