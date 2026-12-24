module HAL:ResourceViews;

import :Types;

SERIALIZE_IMPL(HAL::ResourceView) {}

SERIALIZE_IMPL(HAL::BufferView)
{
	ar& NVP(resource);
}

SERIALIZE_IMPL(HAL::TextureView)
{
	ar& NVP(resource);
}

SERIALIZE_IMPL(HAL::StructuredBufferViewDesc)
{
	ar& NVP(offset);
	ar& NVP(size);
	ar& NVP(counted);
}

namespace HAL
{

	RTXSceneView::RTXSceneView(const Resource::ptr& resource, GPUEntityStorageInterface& frame) :BufferView(std::static_pointer_cast<Buffer>(resource))
	{
		/*	init_desc();*/
		scene = HLSL::RaytracingAccelerationStructure(frame.alloc_descriptor(1, DescriptorHeapIndex{ HAL::DescriptorHeapType::CBV_SRV_UAV, HAL::DescriptorHeapFlags::ShaderVisible }));
		
		scene.create(resource);
	}



	Texture2DView Texture2DView::create_2d_slice(uint slice, GPUEntityStorageInterface& frame)
	{
		TextureViewDesc desc = view_desc;

		desc.array_size = 1;
		desc.first_array_slice = slice;

		return Texture2DView(resource, frame, desc);
	}

	Texture2DView Texture2DView::create_mip(uint mip, GPUEntityStorageInterface& frame)
	{
		TextureViewDesc desc = view_desc;

		desc.mip_slice += mip;
		desc.mip_levels = 1;

		return Texture2DView(resource, frame, desc);
	}
	Texture2DView CubeView::get_face(uint face)
	{
		return faces[face];
	}

	CubeView CubeView::create_mip(uint mip, GPUEntityStorageInterface& frame)
	{
		CubeViewDesc desc = view_desc;

		desc.mip_slice += mip;
		desc.mip_levels = 1;

		return CubeView(resource, frame, desc);
	}


	ResourceView::operator bool() const
	{
		return !!get_resource();
	}


	Resource* BufferView::get_resource() const
	{
		return resource.get();
	}

	BufferView::BufferView(const Buffer::ptr& _resource) : resource(_resource)
	{
	}

	member_item::ptr BufferView::describe(void* data, uint64 size)
	{
		return nullptr;
	}


	TextureResource* TextureView::get_resource() const
	{
		return resource.get();
	}

	TextureView::TextureView(const TextureResource::ptr& _resource) : resource(_resource)
	{
	}

	member_item::ptr TextureView::describe()
	{
		return nullptr;
	}


	void Texture2DView::init(GPUEntityStorageInterface& frame, TextureViewDesc _view_desc)
	{
		view_desc = _view_desc;

		auto& desc = get_desc().as_texture();

		if (view_desc.mip_levels == 0)
		{
			view_desc.mip_levels = desc.mip_levels - view_desc.mip_slice;
		}

		auto hlsl = frame.alloc_descriptor(5, DescriptorHeapIndex{
			                                   HAL::DescriptorHeapType::CBV_SRV_UAV,
			                                   HAL::DescriptorHeapFlags::ShaderVisible
		                                   });

		PROFILE(L"create_views");

		if (desc.is_2d())
		{
			texture_2d = HLSL::Texture2D<>(hlsl[0]);
			rw_texture_2d = HLSL::RWTexture2D<>(hlsl[1]);

			texture_2d_array = HLSL::Texture2DArray<>(hlsl[2]);
			rw_texture_2d_array = HLSL::RWTexture2DArray<>(hlsl[4]);
		}


		if (check(get_desc().flags & HAL::ResFlags::Virtual))
		{
			feedback = HLSL::FeedbackTexture2DMip(hlsl[3]);
		}


		if (check(get_desc().flags & HAL::ResFlags::ShaderResource))
		{
			if (desc.is_2d() && view_desc.array_size == 1)
				texture_2d.create(resource, view_desc.mip_slice, view_desc.mip_levels, view_desc.first_array_slice, view_desc.format);
			else if (desc.is_2d())
				texture_2d_array.create(resource, view_desc.mip_slice, view_desc.mip_levels,
				                      view_desc.first_array_slice, view_desc.array_size);
				//	else if (desc.is_3d())
				//		texture_3d.create(resource, view_desc.mip_slice, view_desc.mip_levels);
			else
				ASSERT(false);
		}

		if (check(get_desc().flags & HAL::ResFlags::UnorderedAccess))
		{
			if (desc.is_2d() && view_desc.array_size == 1)
				rw_texture_2d.create(resource, view_desc.mip_slice, view_desc.first_array_slice);
			else if (desc.is_2d())
				rw_texture_2d_array.create(resource, view_desc.mip_slice, 1, view_desc.first_array_slice, view_desc.array_size);
				//	else if (desc.is_3d())
				//		rw_texture_3d.create(resource, view_desc.mip_slice);
			else
				ASSERT(false);
		}

		if (check(get_desc().flags & HAL::ResFlags::RenderTarget))
		{
			auto rtv = frame.alloc_descriptor(1, DescriptorHeapIndex{
				                                  HAL::DescriptorHeapType::RTV, HAL::DescriptorHeapFlags::None
			                                  });

			render_target = HLSL::RenderTarget<>(rtv[0]);
			//	place_rtv(render_target);
			if (desc.is_2d() && view_desc.array_size == 1 && view_desc.first_array_slice == 0)
			{
				render_target.create_from_2d(resource, view_desc.mip_slice);
			}
			else
			{
				render_target.create_from_2d_array(resource, view_desc.mip_slice, view_desc.first_array_slice, view_desc.array_size);
			}
		}

		if (check(get_desc().flags & HAL::ResFlags::DepthStencil))
		{
			auto dsv = frame.alloc_descriptor(1, DescriptorHeapIndex{
				                                  HAL::DescriptorHeapType::DSV, HAL::DescriptorHeapFlags::None
			                                  });
			depth_stencil = HLSL::DepthStencil<>(dsv[0]);

			if (desc.is_2d() && view_desc.array_size == 1 && view_desc.first_array_slice == 0)
			{
				depth_stencil.create_from_2d(resource, view_desc.mip_slice);
			}
			else
			{
				// array_size > 1 gives a DSV spanning several slices, which is what
				// SV_RenderTargetArrayIndex routing needs (VSM page slices).
				depth_stencil.create_from_2d_array(resource, view_desc.mip_slice, view_desc.first_array_slice, view_desc.array_size);
			}
		}
	}

	Texture2DView::Texture2DView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame) : TextureView(
		resource)
	{
		auto& texture_desc = get_desc().as_texture();
		uint array_size = texture_desc.array_size;

		init(frame, {0, texture_desc.mip_levels, 0, array_size});
	}

	Texture2DView::Texture2DView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame,
	                             TextureViewDesc vdesc) : TextureView(resource)
	{
		init(frame, vdesc);
	}

	Viewport Texture2DView::get_viewport()
	{
		auto& texture_desc = get_desc().as_texture();

		uint scaler = 1 << view_desc.mip_slice;


		Viewport p;
		p.size = float2::max(float2{1.0f, 1.0f}, float2(texture_desc.dimensions.xy) / scaler);
		p.pos = {0, 0};
		p.depths = {0, 1};

		return p;
	}

	sizer_long Texture2DView::get_scissor()
	{
		uint scaler = 1 << view_desc.mip_slice;
		auto& texture_desc = get_desc().as_texture();

		return {
			0, 0, std::max(1u, texture_desc.dimensions.x / scaler),
			std::max(1u, texture_desc.dimensions.y / scaler)
		};
	}

	uint Texture2DView::get_mip_count()
	{
		return view_desc.mip_levels;
	}

	ivec2 Texture2DView::get_size()
	{
		auto& texture_desc = get_desc().as_texture();

		uint scaler = 1 << view_desc.mip_slice;

		return uint2::max(uint2{1, 1}, uint2(texture_desc.dimensions.xy) / scaler);
	}


	void Texture3DView::init(GPUEntityStorageInterface& frame, Texture3DViewDesc _view_desc)
	{
		view_desc = _view_desc;

		auto& desc = get_desc().as_texture();

		if (view_desc.mip_levels == 0)
		{
			view_desc.mip_levels = desc.mip_levels - view_desc.mip_slice;
		}
		auto hlsl = frame.alloc_descriptor(1 + view_desc.mip_levels * 2, DescriptorHeapIndex{
			                                   HAL::DescriptorHeapType::CBV_SRV_UAV,
			                                   HAL::DescriptorHeapFlags::ShaderVisible
		                                   });

		ASSERT(desc.is_3d());


		uint offset = 0;
		mips.resize(view_desc.mip_levels);
		if (check(get_desc().flags & HAL::ResFlags::ShaderResource))
		{
			texture_3d = HLSL::Texture3D<>(hlsl[offset++]);
			texture_3d.create(resource, view_desc.mip_slice, view_desc.mip_levels);

			for (uint i = 0; i < view_desc.mip_levels; i++)
			{
				mips[i].texture_3d = HLSL::Texture3D<>(hlsl[offset++]);
				mips[i].texture_3d.create(resource, view_desc.mip_slice + i, 1);
			}
		}

		if (check(get_desc().flags & HAL::ResFlags::UnorderedAccess))
		{
			for (uint i = 0; i < view_desc.mip_levels; i++)
			{
				mips[i].rw_texture_3d = HLSL::RWTexture3D<>(hlsl[offset++]);
				mips[i].rw_texture_3d.create(resource, view_desc.mip_slice + i);
			}
		}
	}

	Texture3DView::Texture3DView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame) : TextureView(
		resource)
	{
		auto& texture_desc = get_desc().as_texture();
		uint array_size = texture_desc.array_size;

		init(frame, {0, texture_desc.mip_levels});
	}

	Texture3DView::Texture3DView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame,
	                             Texture3DViewDesc vdesc) : TextureView(resource)
	{
		init(frame, vdesc);
	}

	Viewport Texture3DView::get_viewport()
	{
		auto& texture_desc = get_desc().as_texture();

		uint scaler = 1 << view_desc.mip_slice;


		Viewport p;
		p.size = float2::max(float2{1.0f, 1.0f}, float2(texture_desc.dimensions.xy) / scaler);
		p.pos = {0, 0};
		p.depths = {0, 1};
		return p;
	}

	sizer_long Texture3DView::get_scissor()
	{
		uint scaler = 1 << view_desc.mip_slice;
		auto& texture_desc = get_desc().as_texture();

		return {
			0, 0, std::max(1u, texture_desc.dimensions.x / scaler),
			std::max(1u, texture_desc.dimensions.y / scaler)
		};
	}

	uint Texture3DView::get_mip_count()
	{
		return view_desc.mip_levels;
	}

	ivec2 Texture3DView::get_size()
	{
		auto& texture_desc = get_desc().as_texture();

		uint scaler = 1 << view_desc.mip_slice;

		return uint2::max(uint2{1, 1}, uint2(texture_desc.dimensions.xy) / scaler);
	}


	void CubeView::init(GPUEntityStorageInterface& frame, CubeViewDesc _view_desc)
	{
		view_desc = _view_desc;

		auto& desc = get_desc().as_texture();

		if (view_desc.mip_levels == 0)
		{
			view_desc.mip_levels = desc.mip_levels - view_desc.mip_slice;
		}
		auto hlsl = frame.alloc_descriptor(1, DescriptorHeapIndex{
			                                   HAL::DescriptorHeapType::CBV_SRV_UAV,
			                                   HAL::DescriptorHeapFlags::ShaderVisible
		                                   });
		ASSERT(desc.is_2d());
		texture_cube = HLSL::TextureCube<>(hlsl[0]);


		if (check(get_desc().flags & HAL::ResFlags::ShaderResource))
		{
			ASSERT(desc.is_2d());
			texture_cube.create(resource, view_desc.mip_slice, view_desc.mip_levels,
			                   view_desc.first_array_slice / 6);
		}

		if (check(get_desc().flags & HAL::ResFlags::UnorderedAccess))
		{
			TextureViewDesc desc;

			desc.mip_slice = view_desc.mip_slice;
			desc.mip_levels = view_desc.mip_levels;
			desc.array_size = 1;


			for (uint i = 0; i < 6; i++)
			{
				desc.first_array_slice = view_desc.first_array_slice + i;
				faces[i] = Texture2DView(resource, frame, desc);
			}
		}
	}

	CubeView::CubeView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame) : TextureView(resource)
	{
		auto& texture_desc = get_desc().as_texture();
		uint array_size = texture_desc.array_size / 6;

		init(frame, {0, texture_desc.mip_levels, 0, array_size});
	}

	CubeView::CubeView(const TextureResource::ptr& resource, GPUEntityStorageInterface& frame,
	                   CubeViewDesc vdesc) : TextureView(resource)
	{
		init(frame, vdesc);
	}

	Viewport CubeView::get_viewport()
	{
		auto& texture_desc = get_desc().as_texture();

		uint scaler = 1 << view_desc.mip_slice;


		Viewport p;
		p.size = float2::max(float2{1.0f, 1.0f}, float2(texture_desc.dimensions.xy) / scaler);
		p.pos = {0, 0};
		p.depths = {0, 1};

		return p;
	}

	sizer_long CubeView::get_scissor()
	{
		uint scaler = 1 << view_desc.mip_slice;
		auto& texture_desc = get_desc().as_texture();

		return {
			0, 0, std::max(1u, texture_desc.dimensions.x / scaler),
			std::max(1u, texture_desc.dimensions.y / scaler)
		};
	}

	ivec2 CubeView::get_size()
	{
		auto& texture_desc = get_desc().as_texture();

		uint scaler = 1 << view_desc.mip_slice;

		return uint2::max(uint2{1, 1}, uint2(texture_desc.dimensions.xy) / scaler);
	}


	ByteBufferView::ByteBufferView(const Resource::ptr& resource, GPUEntityStorageInterface& frame, ByteBufferViewDesc viewdesc) : BufferView(std::static_pointer_cast<Buffer>(resource))
	{
		auto hlsl = frame.alloc_descriptor(2, DescriptorHeapIndex{
			                                   HAL::DescriptorHeapType::CBV_SRV_UAV,
			                                   HAL::DescriptorHeapFlags::ShaderVisible
		                                   });

		byte_buffer = HLSL::ByteAddressBuffer(hlsl[0]);
		rw_byte_buffer = HLSL::RWByteAddressBuffer(hlsl[1]);

		auto& desc = get_desc().as_buffer();

		if (check(get_desc().flags & HAL::ResFlags::ShaderResource))
		{
			byte_buffer.create(resource, viewdesc.offset, viewdesc.size);
		}

		if (check(get_desc().flags & HAL::ResFlags::UnorderedAccess))
		{
			rw_byte_buffer.create(resource, viewdesc.offset, viewdesc.size);
		}
	}


	CounterView::CounterView(const Resource::ptr& resource, GPUEntityStorageInterface& frame, uint64 offset) :
		BufferView(std::static_pointer_cast<Buffer>(resource)), offset(offset)
	{
		auto hlsl = frame.alloc_descriptor(3, DescriptorHeapIndex{
			                                   HAL::DescriptorHeapType::CBV_SRV_UAV,
			                                   HAL::DescriptorHeapFlags::ShaderVisible
		                                   });

		structured_buffer = HLSL::StructuredBuffer<uint>(hlsl[0]);
		rw_structured_buffer = HLSL::RWStructuredBuffer<uint>(hlsl[1]);
		rw_raw = HLSL::RWBuffer<std::byte>(hlsl[2]);
		auto& desc = get_desc().as_buffer();

		if (check(get_desc().flags & HAL::ResFlags::ShaderResource))
		{
			structured_buffer.create(resource, offset / sizeof(uint), 1);
		}

		if (check(get_desc().flags & HAL::ResFlags::UnorderedAccess))
		{
			rw_structured_buffer.create(resource, offset / sizeof(uint), 1);
			rw_raw.create(resource, Format::R8_UINT, offset, sizeof(uint));
		}
	}
}
