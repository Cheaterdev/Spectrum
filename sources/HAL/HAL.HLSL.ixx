export module HAL:HLSL;


import :Descriptors;
import :DescriptorHeap;

import :Resource;
import :Concepts;

import :Resource.Buffer;

using namespace HAL;

export
{
	namespace HLSL
	{
		struct RaytracingAccelerationStructure : public Handles::SRV
		{
			RaytracingAccelerationStructure() = default;
			RaytracingAccelerationStructure(const Handle& h) : Handles::SRV(h)
			{

			}

			void create(const Resource::ptr& resource);
		};

		template<typename T> concept HasStructuredBuffer =
			requires (T t) {
			t.structured_buffer;
		};


		template<typename T> concept HasRWStructuredBuffer =
			requires (T t) {
			t.rw_structured_buffer;
		};


		template<typename T> concept HasAppendStructuredBuffer =
			requires (T t) {
			t.append_structured_buffer;
		};

		template<typename T> concept HasConsumeStructuredBuffer =
			requires (T t) {
			t.consume_structured_buffer;
		};
		template<typename T> concept HasByteAddressBuffer =
			requires (T t) {
			t.byte_address_buffer;
		};


		template<typename T> concept HasRWByteAddressBuffer =
			requires (T t) {
			t.rw_byte_address_buffer;
		};


		template<typename T> concept HasConstantBuffer =
			requires (T t) {
			t.constant_buffer;
		};

		template<class T>
		struct StructuredBuffer : public Handles::SRV
		{
			using ptr = int;

			StructuredBuffer() = default;
			explicit  StructuredBuffer(const Handle& h) : Handles::SRV(h)
			{

			}
			template<HasStructuredBuffer H>
			StructuredBuffer& operator= (const H& h)
			{
				this->operator=(h.structured_buffer);

				return *this;
			}
			void create(const Resource::ptr& resource, uint64 first_elem = 0, uint64 count = 0);
		};

		template<class T>
		struct ConstantBuffer : public Handles::CBV
		{
			using ptr = int;
			GPUAddressPtr address;
			ConstantBuffer() = default;
			explicit  ConstantBuffer(const Handle& h) : Handles::CBV(h)
			{

			}

			template<HasConstantBuffer H>
			auto operator= (const H& h)
			{
				this->operator=(h.constant_buffer);

				return *this;
			}

			void create(const Resource::ptr& resource, uint64 offset, uint size);
		};

		template<class T>
		struct RWStructuredBuffer : public Handles::UAV
		{
			RWStructuredBuffer() = default;
			explicit  RWStructuredBuffer(const Handle& h) : Handles::UAV(h)
			{

			}


			template<HasRWStructuredBuffer H>
			auto operator= (const H& h)
			{
				this->operator=(h.rw_structured_buffer);

				return *this;
			}

			void create(const Resource::ptr& resource, uint64 first_elem = 0, uint64 count = 0);
		};

		template<class T>
		struct AppendStructuredBuffer : public Handles::UAV
		{
			AppendStructuredBuffer() = default;
			explicit  AppendStructuredBuffer(const Handle& h) : Handles::UAV(h)
			{

			}


			template<HasAppendStructuredBuffer H>
			auto operator= (const H& h)
			{
				this->operator=(h.append_structured_buffer);

				return *this;
			}

			void create(const Resource::ptr& counter_resource, uint64 counter_offset, const Resource::ptr& resource, uint64 first_elem = 0, uint64 count = 0);
		};

		template<class T>
		struct ConsumeStructuredBuffer : public Handles::UAV
		{
			ConsumeStructuredBuffer() = default;
			explicit ConsumeStructuredBuffer(const Handle& h) : Handles::UAV(h)
			{

			}

			template<HasConsumeStructuredBuffer H>
			auto operator= (const H& h)
			{
				this->operator=(h.consume_structured_buffer);
				return *this;
			}

			void create(const Resource::ptr& counter_resource, uint64 counter_offset, const Resource::ptr& resource, uint64 first_elem = 0, uint64 count = 0);
		};

		struct FeedbackTexture2DMip : public Handles::UAV
		{
			FeedbackTexture2DMip() = default;
			explicit FeedbackTexture2DMip(const Handle& h) : Handles::UAV(h)
			{

			}


			void create(const Resource::ptr& texture, const Resource::ptr& feedback);
		};



		struct ByteAddressBuffer : public Handles::SRV
		{
			ByteAddressBuffer() = default;
			explicit ByteAddressBuffer(const Handle& h) : Handles::SRV(h)
			{

			}


			template<HasByteAddressBuffer H>
			auto operator= (const H& h)
			{
				this->operator=(h.byte_address_buffer);

				return *this;
			}
			void create(const Resource::ptr& resource, uint64 offset = 0, uint64 size = 0);
		};


		struct RWByteAddressBuffer : public Handles::UAV
		{
			RWByteAddressBuffer() = default;
			explicit RWByteAddressBuffer(const Handle& h) : Handles::UAV(h)
			{

			}

			template<HasRWByteAddressBuffer H>
			auto operator= (const H& h)
			{
				this->operator=(h.rw_byte_address_buffer);

				return *this;
			}
			void create(const Resource::ptr& resource, uint64 offset = 0, uint64 size = 0);
		};

		template<class T>
		struct Buffer : public Handles::SRV
		{
			Buffer() = default;
			explicit  Buffer(const Handle& h) : Handles::SRV(h)
			{

			}

			void create(const Resource::ptr& resource, Format format, uint64 offset = 0, uint64 size = 0);
		};

		template<class T>
		struct RWBuffer : public Handles::UAV
		{
			RWBuffer() = default;
			explicit RWBuffer(const Handle& h) : Handles::UAV(h)
			{

			}
			void create(const Resource::ptr& resource, Format format, uint64 offset = 0, uint64 size = 0);
		};



		template<typename T> concept HasTexture2D =
			requires (T t) {
			t.texture_2d;
		};


		template<class T = float4>
		struct Texture2D : public Handles::SRV
		{
			Texture2D() = default;
			explicit Texture2D(const Handle& h) : Handles::SRV(h)
			{

			}

			template<class T2>
			Texture2D(const Texture2D<T2>& h) : Handles::SRV(h)
			{

			}

			template<HasTexture2D H>
			auto operator= (const H& h)
			{
				// h.texture_2d pointing at a real descriptor slot but never
				// having been .create()'d means the shader would sample
				// whatever unrelated resource's descriptor last occupied
				// that heap slot -- no D3D12 validation error either way.
				// Root-caused a real bug this way (VSM_Atlas created
				// DepthStencil-only, silently sampling GUI text through its
				// never-written SRV). See Handle::is_written()'s comment.
				ASSERT(!h.texture_2d.is_valid() || h.texture_2d.is_written());
				this->operator=(h.texture_2d);

				return *this;
			}


			void create(const Resource::ptr& resource, uint first_mip = 1, uint mip_levels = 0, uint array_offset = 0, Format format_override = Format::UNKNOWN);
		};


		template<typename T> concept HasTexture2DArray =
			requires (T t) {
			t.texture_2d_array;
		};


		template<class T = float4>
		struct Texture2DArray : public Handles::SRV
		{

			Texture2DArray() = default;
			explicit Texture2DArray(const Handle& h) : Handles::SRV(h)
			{

			}

			template<class T2>
			Texture2DArray(const Texture2DArray<T2>& h) : Handles::SRV(h)
			{

			}


			template<HasTexture2DArray H>
			auto operator= (const H& h)
			{
				// See Texture2D::operator='s comment -- same check, this is
				// the exact assignment pattern that caught VSM_Atlas's bug.
				ASSERT(!h.texture_2d_array.is_valid() || h.texture_2d_array.is_written());
				this->operator=(h.texture_2d_array);

				return *this;
			}


			void create(const Resource::ptr& resource, uint first_mip = 1, uint mip_levels = 0, uint array_offset = 0, uint array_count = 1);
		};


		template<typename T> concept HasTexture3D =
			requires (T t) {
			t.texture_3d;
		};


		template<class T = float4>
		struct Texture3D : public Handles::SRV
		{
			Texture3D() = default;
			explicit Texture3D(const Handle& h) : Handles::SRV(h)
			{

			}

			template<class T2>
			Texture3D(const Texture3D<T2>& h) : Handles::SRV(h)
			{

			}

			template<HasTexture3D H>
			auto operator= (const H& h)
			{
				// See Texture2D::operator='s comment.
				ASSERT(!h.texture_3d.is_valid() || h.texture_3d.is_written());
				this->operator=(h.texture_3d);

				return *this;
			}


			void create(const Resource::ptr& resource, uint first_mip = 1, uint mip_levels = 0);
		};


		template<typename T> concept HasTextureCube =
			requires (T t) {
			t.texture_cube;
		};


		template<class T = float4>
		struct TextureCube : public Handles::SRV
		{

			TextureCube() = default;
			explicit TextureCube(const Handle& h) : Handles::SRV(h)
			{

			}

			template<class T2>
			TextureCube(const TextureCube<T2>& h) : Handles::SRV(h)
			{

			}


			template<HasTextureCube H>
			auto operator= (const H& h)
			{
				// See Texture2D::operator='s comment.
				ASSERT(!h.texture_cube.is_valid() || h.texture_cube.is_written());
				this->operator=(h.texture_cube);

				return *this;
			}


			void create(const Resource::ptr& resource, uint first_mip = 1, uint mip_levels = 0, uint array_offset = 0);
		};
		template<typename T> concept HasRWTexture2D =
			requires (T t) {
			t.rw_texture_2d;
		};

		template<class T = float4>
		struct RWTexture2D : public Handles::UAV
		{
			RWTexture2D() = default;
			explicit RWTexture2D(const Handle& h) : Handles::UAV(h)
			{

			}

			template<class T2>
			RWTexture2D(const RWTexture2D<T2>& h) : Handles::UAV(h)
			{

			}


			template<HasRWTexture2D H>
			auto operator= (const H& h)
			{
				// See Texture2D::operator='s comment (same class of bug,
				// UnorderedAccess instead of ShaderResource).
				ASSERT(!h.rw_texture_2d.is_valid() || h.rw_texture_2d.is_written());
				this->operator=(h.rw_texture_2d);

				return *this;
			}


			void create(const Resource::ptr& resource, uint first_mip = 1, uint array_offset = 0);
		};
		template<typename T> concept HasRWTexture2DArray =
			requires (T t) {
			t.rw_texture_2d_array;
		};
		template<class T = float4>
		struct RWTexture2DArray : public Handles::UAV
		{
			RWTexture2DArray() = default;
			explicit RWTexture2DArray(const Handle& h) : Handles::UAV(h)
			{

			}

			template<class T2>
			RWTexture2DArray(const RWTexture2DArray<T2>& h) : Handles::UAV(h)
			{

			}


			template<HasRWTexture2DArray H>
			auto operator= (const H& h)
			{
				// See Texture2D::operator='s comment.
				ASSERT(!h.rw_texture_2d_array.is_valid() || h.rw_texture_2d_array.is_written());
				this->operator=(h.rw_texture_2d_array);

				return *this;
			}
			void create(const Resource::ptr& resource, uint first_mip = 0, uint mip_levels = 1, uint array_offset = 0, uint array_count = 1);
		};

		template<typename T> concept HasRWTexture3D =
			requires (T t) {
			t.rw_texture_3d;
		};
		template<class T = float4>
		struct RWTexture3D : public Handles::UAV
		{
			RWTexture3D() = default;
			explicit RWTexture3D(const Handle& h) : Handles::UAV(h)
			{

			}
			template<class T2>
			RWTexture3D(const RWTexture3D<T2>& h) : Handles::UAV(h)
			{

			}
			template<HasRWTexture3D H>
			auto operator= (const H& h)
			{
				// See Texture2D::operator='s comment.
				ASSERT(!h.rw_texture_3d.is_valid() || h.rw_texture_3d.is_written());
				this->operator=(h.rw_texture_3d);

				return *this;
			}
			void create(const Resource::ptr& resource, uint first_mip = 1);

		};

		template<class T = float4>
		struct RenderTarget : public Handles::RTV
		{

			RenderTarget() = default;
			explicit RenderTarget(const Handle& h) : Handles::RTV(h)
			{

			}

			template<class T2>
			RenderTarget(const RenderTarget<T2>& h) : Handles::RTV(h)
			{

			}

			void create_from_2d(const Resource::ptr& resource, uint mip_offset = 0);
			void create_from_2d_array(const Resource::ptr& resource, uint mip_offset = 0, uint array_offset = 0, uint array_size = 1);

		};

		template<class T = float>
		struct DepthStencil : public Handles::DSV
		{
			DepthStencil() = default;
			explicit DepthStencil(const Handle& h) : Handles::DSV(h)
			{

			}

			template<class T2>
			DepthStencil(const RenderTarget<T2>& h) : Handles::DSV(h)
			{

			}

			void create_from_2d(const Resource::ptr& resource, uint mip_offset = 0);
			void create_from_2d_array(const Resource::ptr& resource, uint mip_offset = 0, uint array_offset = 0, uint array_size = 1);

		};

	}

	template<class T>
	class Pointer
	{
		uint ptr;

	public:

		void operator=(const HLSL::ConstantBuffer<T>& t)
		{
			ptr = t.get_offset();
		}

		SERIALIZE()
		{
			ar& NVP(ptr);
		}
	};
}

namespace HLSL
{

	template<class T>
	void StructuredBuffer<T>::create(const Resource::ptr& resource, uint64 first_elem, uint64 count)
	{
		auto buffer_desc = resource->get_desc().as_buffer();
		if (count == 0) count = static_cast<uint>(buffer_desc.size_in_bytes / sizeof(Underlying<T>));

		HAL::Views::ShaderResource desc = { resource, Format::UNKNOWN, HAL::Views::ShaderResource::Buffer {first_elem, static_cast<uint>(count), sizeof(Underlying<T>), false} };
		Handle::operator=(std::move(desc));
	}


	template<class T>
	void ConstantBuffer<T>::create(const Resource::ptr& resource, uint64 offset, uint size)
	{
		auto buffer_desc = resource->get_desc().as_buffer();
		address = resource->get_ptr<HAL::Buffer>()->get_address()+(offset);
		HAL::Views::ConstantBuffer desc = { resource, offset, size };
		Handle::operator=(std::move(desc));
	}


	template<class T>
	void RWStructuredBuffer<T>::create(const Resource::ptr& resource, uint64 first_elem, uint64 count)
	{
		auto buffer_desc = resource->get_desc().as_buffer();
		if (count == 0) count = static_cast<uint>(buffer_desc.size_in_bytes / sizeof(Underlying<T>));

		HAL::Views::UnorderedAccess desc = { resource, Format::UNKNOWN, HAL::Views::UnorderedAccess::Buffer {(uint)first_elem, static_cast<uint>(count), sizeof(Underlying<T>), false, 0, nullptr} };
		Handle::operator=(std::move(desc));
	}


	template<class T>
	void AppendStructuredBuffer<T>::create(const Resource::ptr& counter_resource, uint64 counter_offset, const Resource::ptr& resource, uint64 first_elem, uint64 count)
	{
		HAL::Views::UnorderedAccess desc = { resource, Format::UNKNOWN, HAL::Views::UnorderedAccess::Buffer {(uint)first_elem, static_cast<uint>(count), sizeof(Underlying<T>), false, counter_offset, counter_resource} };
		Handle::operator=(std::move(desc));
	}

	template<class T>
	void ConsumeStructuredBuffer<T>::create(const Resource::ptr& counter_resource, uint64 counter_offset, const Resource::ptr& resource, uint64 first_elem, uint64 count)
	{
		HAL::Views::UnorderedAccess desc = { resource, Format::UNKNOWN, HAL::Views::UnorderedAccess::Buffer {(uint)first_elem, static_cast<uint>(count), sizeof(Underlying<T>), false, counter_offset, counter_resource} };
		Handle::operator=(std::move(desc));
	}
	template<class T>
	void Buffer<T>::create(const Resource::ptr& resource, Format format, uint64 first_elem, uint64 count)
	{
		auto buffer_desc = resource->get_desc().as_buffer();
		if (count == 0) count = static_cast<uint64>(buffer_desc.size_in_bytes / sizeof(Underlying<T>));

		HAL::Views::ShaderResource desc = { resource, format, HAL::Views::ShaderResource::Buffer {(uint)first_elem, static_cast<uint>(count), 0, false} };
		Handle::operator= (std::move(desc));
	}


	template<class T>
	void RWBuffer<T>::create(const Resource::ptr& resource, Format format, uint64 first_elem, uint64 count)
	{
		auto buffer_desc = resource->get_desc().as_buffer();
		if (count == 0) count = static_cast<uint>(buffer_desc.size_in_bytes / sizeof(Underlying<T>));


		HAL::Views::UnorderedAccess desc = { resource, format, HAL::Views::UnorderedAccess::Buffer {(uint)first_elem, static_cast<uint>(count), 0, false, 0, nullptr} };
		Handle::operator= (std::move(desc));
	}




	template<class T>
	void Texture2D<T>::create(const Resource::ptr& resource, uint first_mip, uint mip_levels, uint array_offset, Format format_override)
	{
		auto texture_desc = resource->get_desc().as_texture();
		// UNKNOWN (the default) means "use the resource's own format" -- an
		// explicit override lets a caller reinterpret the SRV as the format's
		// _SRGB sibling (see Format::to_srgb()) without touching the resource.
		Format format = (format_override == Format::UNKNOWN) ? texture_desc.format.to_srv() : format_override;

		bool is_array = texture_desc.array_size > 1;
		if (is_array)
		{
			auto desc = HAL::Views::ShaderResource{
				.resource = resource,
				.format = format,
				.view = HAL::Views::ShaderResource::Texture2DArray
					{
						.most_detailed_mip = first_mip,
						.mip_levels = mip_levels,
						.first_array_slice = array_offset,
						.array_size = 1,
						.plane_slice = 0,
						.resource_min_lod_clamp = 0
					}
			};
			Handle::operator= (std::move(desc));
		}
		else
		{
			auto desc = HAL::Views::ShaderResource{
				.resource = resource,
				.format = format,
				.view = HAL::Views::ShaderResource::Texture2D
					{
						.most_detailed_mip = first_mip,
						.mip_levels = mip_levels,
						.resource_min_lod_clamp = 0
					}
			};
			Handle::operator= (std::move(desc));
		}
	}


	template<class T>
	void RWTexture2D<T>::create(const Resource::ptr& resource, uint first_mip, uint array_offset)
	{
		auto texture_desc = resource->get_desc().as_texture();
		bool is_array = texture_desc.array_size > 1;


		if (!is_array)
		{
			auto desc = HAL::Views::UnorderedAccess{
			.resource = resource,
			.format = resource->get_desc().as_texture().format.to_srv(),
			.view = HAL::Views::UnorderedAccess::Texture2D
				{
					.mip_slice = first_mip,
					.plane_slice = 0
				}
			};
			Handle::operator= (std::move(desc));
		}
		else
		{

			auto desc = HAL::Views::UnorderedAccess{
				.resource = resource,
				.format = resource->get_desc().as_texture().format.to_srv(),
				.view = HAL::Views::UnorderedAccess::Texture2DArray
					{
						.mip_slice = first_mip,
						.first_array_slice = array_offset,
						.array_size = 1,
						.plane_slice = 0
					}
			};
			Handle::operator= (std::move(desc));
		}
	}

	template<class T>
	void Texture2DArray<T>::create(const Resource::ptr& resource, uint first_mip, uint mip_levels, uint array_offset, uint array_count)
	{
		auto desc = HAL::Views::ShaderResource{
			.resource = resource,
			.format = resource->get_desc().as_texture().format.to_srv(),
			.view = HAL::Views::ShaderResource::Texture2DArray
					{
						.most_detailed_mip = first_mip,
						.mip_levels = mip_levels,
						.first_array_slice = array_offset,
						.array_size = array_count,
						.plane_slice = 0,
						.resource_min_lod_clamp = 0
					}
		};
		Handle::operator= (std::move(desc));
	}


	template<class T>
	void RWTexture2DArray<T>::create(const Resource::ptr& resource, uint first_mip, uint mip_levels, uint array_offset, uint array_count)
	{
		auto desc = HAL::Views::UnorderedAccess{
				.resource = resource,
				.format = resource->get_desc().as_texture().format.to_srv(),
				.view = HAL::Views::UnorderedAccess::Texture2DArray
					{
						.mip_slice = first_mip,
						.first_array_slice = array_offset,
						.array_size = array_count,
						.plane_slice = 0
					}
		};
		Handle::operator= (std::move(desc));
	}

	template<class T>
	void Texture3D<T>::create(const Resource::ptr& resource, uint first_mip, uint mip_levels)
	{
		auto desc = HAL::Views::ShaderResource{
				.resource = resource,
				.format = resource->get_desc().as_texture().format.to_srv(),
				.view = HAL::Views::ShaderResource::Texture3D
						{
							.most_detailed_mip = first_mip,
							.mip_levels = mip_levels,
							.resource_min_lod_clamp = 0
						}
		};
		Handle::operator= (std::move(desc));
	}

	template<class T>
	void RWTexture3D<T>::create(const Resource::ptr& resource, uint first_mip)
	{
		auto desc = HAL::Views::UnorderedAccess{
				.resource = resource,
				.format = resource->get_desc().as_texture().format.to_srv(),
				.view = HAL::Views::UnorderedAccess::Texture3D
						{
							.mip_slice = uint(first_mip),
							.first_w_slice = 0,
							.w_size = resource->get_desc().as_texture().dimensions.z >> uint(first_mip)
						}
		};
		Handle::operator= (std::move(desc));
	}

	template<class T>
	void TextureCube<T>::create(const Resource::ptr& resource, uint first_mip, uint mip_levels, uint cube_offset)
	{
		if (cube_offset > 0)
		{
			auto desc = HAL::Views::ShaderResource{
			resource,
			resource->get_desc().as_texture().format.to_srv(),
			HAL::Views::ShaderResource::CubeArray{
				.most_detailed_mip = 0,
				.mip_levels = resource->get_desc().as_texture().mip_levels,
				.first_2d_array_face = cube_offset * 6,
				.num_cubes = 1,
				.resource_min_lod_clamp = 0
			}
			};
			Handle::operator= (std::move(desc));

		}
		else
		{

			auto desc = HAL::Views::ShaderResource{
				resource,
				resource->get_desc().as_texture().format.to_srv(),
				HAL::Views::ShaderResource::Cube{
					.most_detailed_mip = 0,
					.mip_levels = resource->get_desc().as_texture().mip_levels,
					.resource_min_lod_clamp = 0
				}
			};
			Handle::operator= (std::move(desc));

		}
	}



	template<class T>
	void RenderTarget<T>::create_from_2d(const Resource::ptr& resource, uint first_mip)
	{
		auto desc = HAL::Views::RenderTarget{
			.resource = resource,
			.format = resource->get_desc().as_texture().format.to_srv(),
			.view = HAL::Views::RenderTarget::Texture2D
				{
					.mip_slice = first_mip,
					.plane_slice = 0
				}
		};
		Handle::operator= (std::move(desc));
	}






	template<class T>
	void RenderTarget<T>::create_from_2d_array(const Resource::ptr& resource, uint first_mip, uint array_id, uint array_size)
	{
		auto desc = HAL::Views::RenderTarget{
	.resource = resource,
	.format = resource->get_desc().as_texture().format.to_srv(),
	.view = HAL::Views::RenderTarget::Texture2DArray
		{
			.mip_slice = first_mip,
			.first_array_slice = uint(array_id),
			.array_size = array_size,
			.plane_slice = 0
		}
		};
		Handle::operator= (std::move(desc));


	}





	template<class T>
	void DepthStencil<T>::create_from_2d(const Resource::ptr& resource, uint first_mip)
	{
		auto desc = HAL::Views::DepthStencil{
		.resource = resource,
		.format = resource->get_desc().as_texture().format.to_dsv(),
		.flags = HAL::Views::DepthStencil::Flags::None,
		.view = HAL::Views::DepthStencil::Texture2D
			{
				.mip_slice = first_mip
			}
		};
		Handle::operator= (std::move(desc));
	}






	template<class T>
	void DepthStencil<T>::create_from_2d_array(const Resource::ptr& resource, uint first_mip, uint array_id, uint array_size)
	{
		auto desc = HAL::Views::DepthStencil{
		.resource = resource,
		.format = resource->get_desc().as_texture().format.to_dsv(),
		.flags = HAL::Views::DepthStencil::Flags::None,
		.view = HAL::Views::DepthStencil::Texture2DArray
			{
				.mip_slice = first_mip,
				.first_array_slice = array_id,
				.array_size = array_size,
			}
		};
		Handle::operator= (std::move(desc));
	}

}