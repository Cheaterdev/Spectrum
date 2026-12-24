export module HAL:ResourceViews;

import :Types;
import :HLSL;
import :Device;
import :FrameManager;
import :Resource.Buffer;
import :Resource.Texture;

import Core;
export
{
	namespace HAL
	{
		// For debug UIs: a tree with the values of `count` elements of `type`. Not a template, or every file
		// that uses a structured buffer would compile the viewer for its elements again.
		member_item::ptr describe_elements(const std::type_info& type, void* data, uint64 count);
		member_item::ptr describe_table_elements(const std::type_info& type, void* data, uint64 count);

		struct TextureViewDesc
		{
			//	uint plane_slice;
			uint mip_slice = 0;
			uint mip_levels = 0;
			uint first_array_slice = 0;
			uint array_size = 0;
			// UNKNOWN (default) means "use the resource's own format" -- set
			// explicitly to reinterpret the view (e.g. Format::to_srgb()),
			// see Texture2D<T>::create()'s own format_override parameter.
			// Kept last so existing positional {mip_slice, mip_levels, ...}
			// brace-inits elsewhere stay correct with this field defaulted.
			Format format = Format::UNKNOWN;
		};

		struct CubeViewDesc
		{
			uint mip_slice = 0;
			uint mip_levels = 0;
			uint first_array_slice = 0;
			uint array_size = 0;
		};

		struct Texture3DViewDesc
		{
			uint mip_slice = 0;
			uint mip_levels = 0;
		};

		class ResourceView
		{
			virtual Resource* get_resource() const = 0;

		public:
			ResourceView() = default;

			auto get_desc() const
			{
				return get_resource()->get_desc();
			}

			operator bool() const;

			SERIALIZE_DECL();
		};

		class BufferView : public ResourceView
		{
		public:
			using ResourceType = Buffer;
			Buffer::ptr resource;

			Resource* get_resource() const override;

			BufferView() = default;

			BufferView(const Buffer::ptr& _resource);

			virtual member_item::ptr describe(void* data, uint64 size);
			SERIALIZE_DECL();
		};

		class StructuredBufferViewBase: public BufferView
		{

		public:

			using BufferView::BufferView;

		   // For debug UIs: the element type's compiler name (e.g. "struct Table::Dev::Foo"), and where the
		   // counter lives when the buffer is counted (null / NONE when it isn't).
		   virtual std::string get_element_type_name() const = 0;
		   virtual CounterType get_counter_type() const = 0;
		   virtual Buffer::ptr get_counter_resource() = 0;
		   virtual uint64 get_counter_byte_offset() const = 0;

		   virtual uint get_element_size() const =0;
		   		   virtual 	uint64 get_count() const=0;
	
		};
		class TextureView : public ResourceView
		{
		public:
			using ResourceType = TextureResource;
			TextureResource::ptr resource;

			TextureResource* get_resource() const override;

		public:
			TextureView() = default;

			TextureView(const TextureResource::ptr& _resource);


			virtual member_item::ptr describe();


			SERIALIZE_DECL();
		};


		struct FormattedBufferViewDesc
		{
			uint64 offset;
			uint64 size;
		};

		template <class T, Format::Formats _format>
		class FormattedBufferView : public BufferView
		{
		public:
			using Desc = FormattedBufferViewDesc;

			Desc desc;
			FormattedBufferView() = default;
			HLSL::Buffer<T> buffer;
			HLSL::RWBuffer<T> rw_buffer;

			void init(GPUEntityStorageInterface& frame)
			{
				Format format = _format;
				buffer = HLSL::Buffer<T>(frame.alloc_descriptor(1, DescriptorHeapIndex{
					                                                HAL::DescriptorHeapType::CBV_SRV_UAV,
					                                                HAL::DescriptorHeapFlags::ShaderVisible
				                                                }));
				buffer.create(resource, format, static_cast<uint>(desc.offset / sizeof(Underlying<T>)),
				              static_cast<uint>(desc.size / sizeof(Underlying<T>)));

				//
				if (check(get_desc().flags & HAL::ResFlags::UnorderedAccess))
				{
					rw_buffer = HLSL::RWBuffer<T>(frame.alloc_descriptor(1, DescriptorHeapIndex{
						                                                    HAL::DescriptorHeapType::CBV_SRV_UAV,
						                                                    HAL::DescriptorHeapFlags::ShaderVisible
					                                                    }));
					rw_buffer.create(resource, format, static_cast<uint>(desc.offset / sizeof(Underlying<T>)),
					                static_cast<uint>(desc.size / sizeof(Underlying<T>)));
				}
			}


			FormattedBufferView(const Resource::ptr& resource, GPUEntityStorageInterface& frame,
			                    FormattedBufferViewDesc _desc) : BufferView(std::static_pointer_cast<Buffer>(resource)),
			                                                     desc(_desc)
			{
				init(frame);
			}


			FormattedBufferView(const Resource::ptr& resource, GPUEntityStorageInterface& frame) : BufferView(
				std::static_pointer_cast<Buffer>(resource))
			{
				auto& res_desc = get_desc().as_buffer();

				desc.offset = 0;
				desc.size = res_desc.size_in_bytes;

				init(frame);
			}

			~FormattedBufferView()
			{
			}

			void write(uint64 offset, T* data, uint64 count)
			{
				std::memcpy(resource->buffer_data + offset, data, sizeof(Underlying<T>) * count);
			}

			ResourceAddress get_resource_address(uint offset = 0) const
			{
				return resource->get_resource_address().offset(desc.offset + offset * sizeof(Underlying<T>));
			}
		};


		class RTXSceneView : public BufferView
		{
			Buffer::ptr resource_buffer;

		public:
			HLSL::RaytracingAccelerationStructure scene;

			RTXSceneView() = default;
			RTXSceneView(const Resource::ptr& resource, GPUEntityStorageInterface& frame);
		};

		class Texture2DView : public TextureView
		{
			TextureViewDesc view_desc;

		public:
			HLSL::Texture2D<> texture_2d;
			HLSL::RWTexture2D<> rw_texture_2d;

			HLSL::FeedbackTexture2DMip feedback;
			//	HLSL::Texture3D<> texture_3d;
			//	HLSL::RWTexture3D<> rw_texture_3d;


			HLSL::Texture2DArray<> texture_2d_array;
			HLSL::RWTexture2DArray<> rw_texture_2d_array;

			HLSL::RenderTarget<> render_target;
			HLSL::DepthStencil<> depth_stencil;

		public:
			void init(GPUEntityStorageInterface& frame, TextureViewDesc _view_desc);

			Texture2DView() = default;


			Texture2DView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame);

			Texture2DView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame,
			              TextureViewDesc vdesc);


			Viewport get_viewport();

			sizer_long get_scissor();

			uint get_mip_count();

			ivec2 get_size();

			Texture2DView create_2d_slice(uint slice, GPUEntityStorageInterface& frame);

			Texture2DView create_mip(uint mip, GPUEntityStorageInterface& frame);
		};


		class Texture3DView : public TextureView
		{
			Texture3DViewDesc view_desc;

		public:
			HLSL::Texture3D<> texture_3d;

			struct Mip
			{
				HLSL::Texture3D<> texture_3d;
				HLSL::RWTexture3D<> rw_texture_3d;
			};

			std::vector<Mip> mips;

		public:
			void init(GPUEntityStorageInterface& frame, Texture3DViewDesc _view_desc);

			Texture3DView() = default;


			Texture3DView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame);

			Texture3DView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame,
			              Texture3DViewDesc vdesc);


			Viewport get_viewport();

			sizer_long get_scissor();

			uint get_mip_count();

			ivec2 get_size();
		};


		class CubeView : public TextureView
		{
			CubeViewDesc view_desc;

		public:
			HLSL::TextureCube<> texture_cube;


			std::array<Texture2DView, 6> faces;

		public:
			void init(GPUEntityStorageInterface& frame, CubeViewDesc _view_desc);

			CubeView() = default;


			CubeView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame);

			CubeView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame,
			         CubeViewDesc vdesc);


			Viewport get_viewport();

			sizer_long get_scissor();

			ivec2 get_size();

			Texture2DView get_face(uint face);

			CubeView create_mip(uint mip, GPUEntityStorageInterface& frame);
		};

			struct ByteBufferViewDesc
			{
				uint64 offset;
		 		uint64 size;
		
			};
		class ByteBufferView : public BufferView
		{
		public:
			using Desc = ByteBufferViewDesc;
			HLSL::ByteAddressBuffer byte_buffer;
			HLSL::RWByteAddressBuffer rw_byte_buffer;

			ByteBufferView() = default;

			ByteBufferView(const Resource::ptr& resource, GPUEntityStorageInterface& frame, ByteBufferViewDesc viewdesc);

			template <class T>
			void write(uint64 offset, T* data, uint64 count)
			{
				std::memcpy(resource->buffer_data + offset, data, sizeof(Underlying<T>) * count);
			}
		};


		class CounterView : public BufferView
		{
		public:
			HLSL::StructuredBuffer<uint> structured_buffer;
			HLSL::RWStructuredBuffer<uint> rw_structured_buffer;
			HLSL::RWBuffer<std::byte> rw_raw;
			CounterView() = default;
			uint64 offset;

			CounterView(const Resource::ptr& resource, GPUEntityStorageInterface& frame, uint64 offset = 0);
		};


		struct StructuredBufferViewDesc
		{
			uint64 offset;
			uint64 size;
			CounterType counted;

			SERIALIZE_DECL();
		};

		template <class T>
		class StructuredBufferView : public StructuredBufferViewBase
		{
			uint offset;

		public:
			using Desc = StructuredBufferViewDesc;
			using UnderlyingType = Underlying<T>;

			Desc desc;
			HLSL::RWBuffer<std::byte> rw_raw;
			//	HLSL::ConstBuffer<T> constBuffer;
			HLSL::StructuredBuffer<T> structured_buffer;
			HLSL::RWStructuredBuffer<T> rw_structured_buffer;
			HLSL::AppendStructuredBuffer<T> append_structured_buffer;
		  	HLSL::ConsumeStructuredBuffer<T> consume_structured_buffer;

			StructuredBufferView() = default;
			CounterView counter_view;

		public:

			virtual uint get_element_size() const  override
			{
				return sizeof(UnderlyingType);
			}




				 member_item::ptr describe(void* data, uint64 size) override {


				return describe_elements(typeid(UnderlyingType), data, size / get_element_size());
			}


		   


			uint get_data_offset() const
			{
				return offset / sizeof(UnderlyingType);
			}

			uint get_data_offset_in_bytes(uint offset = 0) const
			{
				return this->offset + offset * sizeof(UnderlyingType);
			}


			uint get_counter_offset() const
			{
				return 0;
			}

			Buffer::ptr get_counter_buffer()
			{
				if (desc.counted == CounterType::HelpBuffer)
					return counter_view.resource;

				return resource;
			}

			// Count buffer for exec_indirect. An uncounted buffer has none: handing
			// get_counter_buffer()'s fallback (the args buffer itself) to
			// ExecuteIndirect / vkCmd*IndirectCount reads the first argument as the
			// command count.
			Buffer::ptr get_indirect_count_buffer()
			{
				return desc.counted == CounterType::None ? nullptr : get_counter_buffer();
			}

			uint64 get_count()  const	 override
			{
				return desc.size / sizeof(UnderlyingType);
			}

			std::string get_element_type_name() const override { return typeid(UnderlyingType).name(); }
			CounterType get_counter_type() const override { return desc.counted; }

			Buffer::ptr get_counter_resource() override
			{
				return desc.counted == CounterType::None ? nullptr : get_counter_buffer();
			}

			// A SELF counter sits at the start of this view's range; a help buffer's counter at its start.
			uint64 get_counter_byte_offset() const override
			{
				return desc.counted == CounterType::Self ? desc.offset : 0;
			}

			void init(GPUEntityStorageInterface& frame)
			{
				offset = uint(desc.offset);
				uint64 size = desc.size;

				if (desc.counted == CounterType::Self)
				{
					const uint local_offset = static_cast<uint>(resource->get_device().counter_prefix(sizeof(Underlying<T>)));
					if (size == 0) size = get_desc().as_buffer().size_in_bytes;
					size -= local_offset;
					offset += local_offset;

					counter_view = resource->create_view<CounterView>(frame, desc.offset);
				}

				if (desc.counted == CounterType::HelpBuffer)
				{
					counter_view = counter_view.resource->create_view<CounterView>(frame, 0);
				}

				auto hlsl = frame.alloc_descriptor(6, DescriptorHeapIndex{
					                                   HAL::DescriptorHeapType::CBV_SRV_UAV,
					                                   HAL::DescriptorHeapFlags::ShaderVisible
				                                   });

				structured_buffer = HLSL::StructuredBuffer<T>(hlsl[0]);
				rw_structured_buffer = HLSL::RWStructuredBuffer<T>(hlsl[1]);
				append_structured_buffer = HLSL::AppendStructuredBuffer<T>(hlsl[2]);
				consume_structured_buffer		  = HLSL::ConsumeStructuredBuffer<T>(hlsl[3]);

				rw_raw = HLSL::RWBuffer<std::byte>(hlsl[4]);

				//		constBuffer = HLSL::ConstBuffer<T>(hlsl[4]);

				//		constBuffer.create(resource, offset,size);

				if (check(get_desc().flags & HAL::ResFlags::ShaderResource) && !check(
					get_desc().flags & HAL::ResFlags::Raytracing))
				{
					structured_buffer.create(resource, static_cast<uint>(offset / sizeof(Underlying<T>)),
					                        static_cast<uint>(size / sizeof(Underlying<T>)));
				}


				if (check(get_desc().flags & HAL::ResFlags::UnorderedAccess) && !check(
					get_desc().flags & HAL::ResFlags::Raytracing))
				{
					rw_structured_buffer.create(resource, static_cast<uint>(offset / sizeof(Underlying<T>)),
					                          static_cast<uint>(size / sizeof(Underlying<T>)));
					rw_raw.create(resource, Format::R8_UINT, static_cast<uint>(offset), static_cast<uint>(size));

					if (desc.counted != CounterType::None)
					{
										append_structured_buffer.create(get_counter_buffer(), get_counter_offset(), resource,
						                              static_cast<uint>(offset / sizeof(Underlying<T>)),
						                              static_cast<uint>(size / sizeof(Underlying<T>)));

						consume_structured_buffer.create(get_counter_buffer(), get_counter_offset(), resource,
						                              static_cast<uint>(offset / sizeof(Underlying<T>)),
						                              static_cast<uint>(size / sizeof(Underlying<T>)));
					}
		
				}
			}


			StructuredBufferView(const Resource::ptr& resource, GPUEntityStorageInterface& frame,
			                     StructuredBufferViewDesc _desc) :
				StructuredBufferViewBase(std::static_pointer_cast<Buffer>(resource)), desc(_desc)
			{
				ASSERT(std::dynamic_pointer_cast<Buffer>(resource));
				init(frame);
			}


			StructuredBufferView(const Resource::ptr& resource, GPUEntityStorageInterface& frame) : StructuredBufferViewBase(
				std::static_pointer_cast<Buffer>(resource))
			{
				ASSERT(std::dynamic_pointer_cast<Buffer>(resource));
				auto& res_desc = get_desc().as_buffer();

				desc.offset = 0;
				desc.size = res_desc.size_in_bytes;
				desc.counted = CounterType::None;

				init(frame);
			}


			StructuredBufferView(Device& device, uint64 count, CounterType counted = CounterType::None,
			                     HAL::ResFlags flags = HAL::ResFlags::ShaderResource,
			                     HAL::HeapType heap_type = HAL::HeapType::DEFAULT) :
				StructuredBufferViewBase(std::make_shared<HAL::Buffer>(device,
					HAL::ResourceDesc::buffer(
						count * sizeof(T) + (counted == CounterType::Self) * device.counter_prefix(sizeof(Underlying<T>)),
						flags), heap_type))

			{
				resource->set_name("StructuredBufferView");
				auto& res_desc = get_desc().as_buffer();

				desc.offset = 0;
				desc.size = res_desc.size_in_bytes;
				desc.counted = counted;

				if (desc.counted == CounterType::HelpBuffer)
				{
					counter_view.resource = std::make_shared<HAL::Buffer>(device,
						HAL::ResourceDesc::buffer(4, flags), HeapType::DEFAULT);
				}
				init(device.get_static_gpu_data());
			}

			Handle get_uav_clear() { return rw_raw; }

			void write(uint64 offset, const T* data, uint64 count)
			{
				std::memcpy(resource->buffer_data + offset, data, sizeof(Underlying<T>) * count);
			}


			ResourceAddress get_resource_address(uint offset = 0) const
			{
				return resource->get_resource_address().offset(desc.offset + offset * sizeof(Underlying<T>));
			}


			HAL::Views::IndexBuffer get_index_buffer_view() //requires (std::is_same_v(T, uint))
			{
				HAL::Views::IndexBuffer view;
				view.offset_in_bytes = desc.offset;
				view.format = HAL::Format::R32_UINT; // is_32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
				view.size_in_bytes = desc.size;
				view.resource = resource;
				return view;
			}

			SERIALIZE()
			{
				ar & NVP(resource);
				ar & NVP(desc);

				IF_LOAD()
				{
					if (resource)
						init(resource->get_device().get_static_gpu_data());
				}
			}
		};


		using IndexBuffer = StructuredBufferView<unsigned int>;
	}
}
