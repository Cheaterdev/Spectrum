module HAL:Types;

import :Resource.Buffer;

SERIALIZE_IMPL(HAL::StencilDesc)
{
	ar& NVP(stencil_fail_op);
	ar& NVP(stencil_depth_fail_op);
	ar& NVP(stencil_pass_op);
	ar& NVP(stencil_func);
}

SERIALIZE_IMPL(HAL::RasterizerState)
{
	ar& NVP(cull_mode);
	ar& NVP(fill_mode);
	ar& NVP(conservative);
	ar& NVP(depth_bias);
	ar& NVP(depth_bias_clamp);
	ar& NVP(slope_scaled_depth_bias);
}

SERIALIZE_IMPL(HAL::RenderTarget)
{
	ar& NVP(enabled);
	ar& NVP(source);
	ar& NVP(dest);
	ar& NVP(dest_alpha);
	ar& NVP(source_alpha);
}

SERIALIZE_IMPL(HAL::BlendState)
{
	ar& NVP(independ_blend);

	// The targets are in the saved format twice.
	ar& NVP(render_target);
	for (auto& r : render_target)
		ar& NVP(r);
}

SERIALIZE_IMPL(HAL::RenderTargetState)
{
	ar& NVP(enable_depth);
	ar& NVP(enable_depth_write);
	ar& NVP(ds_format);
	ar& NVP(rtv_formats);
	ar& NVP(func);
	ar& NVP(enable_stencil);
	ar& NVP(stencil_read_mask);
	ar& NVP(stencil_write_mask);
	ar& NVP(stencil_desc);
}

SERIALIZE_IMPL(HAL::TextureDesc)
{
	ar& NVP(dimensions);
	ar& NVP(array_size);
	ar& NVP(mip_levels);
	ar& NVP(format);
}

SERIALIZE_IMPL(HAL::BufferDesc)
{
	ar& NVP(size_in_bytes);
}

SERIALIZE_IMPL(HAL::FeedbackDesc)
{
	ar& NVP(texture);
}

SERIALIZE_IMPL(HAL::ResourceDesc)
{
	ar& NVP(desc);
	ar& NVP(flags);
}

SERIALIZE_IMPL(HAL::ShaderMacro)
{
	ar& NVP(name)& NVP(value);
}

SERIALIZE_IMPL(HAL::ShaderHeader)
{
	ar& NVP(file_name);
	ar& NVP(entry_point);
	ar& NVP(flags);
	ar& NVP(macros);
	ar& NVP(contains_text);
}

// Shader headers are also printed to the log.
SERIALIZE_INSTANTIATE(SimpleLogArchive, HAL::ShaderMacro)
SERIALIZE_INSTANTIATE(SimpleLogArchive, HAL::ShaderHeader)

namespace HAL
{
	bool StencilDesc::operator==(const StencilDesc&) const = default;
	std::strong_ordering StencilDesc::operator<=>(const StencilDesc&) const = default;

	bool RasterizerState::operator==(const RasterizerState&) const = default;
	std::partial_ordering RasterizerState::operator<=>(const RasterizerState&) const = default;

	bool RenderTarget::operator==(const RenderTarget&) const = default;
	std::strong_ordering RenderTarget::operator<=>(const RenderTarget&) const = default;

	bool BlendState::operator==(const BlendState&) const = default;
	std::strong_ordering BlendState::operator<=>(const BlendState& r) const
	{
		if (independ_blend == r.independ_blend)
		{
			for (int i = 0; i < 8; i++)
			{
				if (render_target[i] != r.render_target[i])
					return render_target[i] <=> r.render_target[i];
			}
		}

		return independ_blend <=> r.independ_blend;
	}

	bool RenderTargetState::operator==(const RenderTargetState&) const = default;
	std::strong_ordering RenderTargetState::operator<=>(const RenderTargetState&) const = default;

	bool TextureDesc::operator==(const TextureDesc&) const = default;
	std::strong_ordering TextureDesc::operator<=>(const TextureDesc&) const = default;

	bool BufferDesc::operator==(const BufferDesc&) const = default;
	std::strong_ordering BufferDesc::operator<=>(const BufferDesc&) const = default;

	bool FeedbackDesc::operator==(const FeedbackDesc&) const = default;
	std::strong_ordering FeedbackDesc::operator<=>(const FeedbackDesc&) const = default;

	bool ResourceDesc::operator==(const ResourceDesc&) const = default;
	std::strong_ordering ResourceDesc::operator<=>(const ResourceDesc&) const = default;

		GPUAddressPtr ResourceAddress::get_ptr() const { return resource ? (resource->get_address() + resource_offset) : 0;}

	ResourceState ResourceState::operator |(const ResourceState& state)const
	{
		ResourceState other = *this;
		other |= state;
		return other;

	}
	const ResourceState& ResourceState::operator |=(const ResourceState& state)
	{

		operation |= state.operation;
		access |= state.access;
		layout |= state.layout;

		//ASSERT(layout == state.layout);
		return *this;
	}


	ResourceState ResourceState::operator &(const ResourceState& state)const
	{
		ResourceState other = *this;
		other &= state;
		return other;

	}
	const ResourceState& ResourceState::operator&=(const ResourceState& state)
	{

		operation &= state.operation;
		access &= state.access;
		layout &= state.layout;

		//ASSERT(layout == state.layout);
		return *this;
	}
	bool ResourceState::has_write_bits() const
	{

		static const BarrierAccess access_write = BarrierAccess::DEPTH_STENCIL_WRITE | BarrierAccess::RENDER_TARGET | BarrierAccess::UNORDERED_ACCESS | BarrierAccess::RAYTRACING_ACCELERATION_STRUCTURE_WRITE;
		if (check(access & access_write)) return true;

		static const TextureLayout layout_direct = TextureLayout::UNORDERED_ACCESS | TextureLayout::DEPTH_STENCIL_WRITE | TextureLayout::RENDER_TARGET | TextureLayout::COPY_DEST;
		if (check(layout & layout_direct))
			return true;

		return false;
	}

		 bool ResourceState::has_copy_bits() const
	{

		static const TextureLayout layout_direct = TextureLayout::COPY_DEST;
		if (check(layout & layout_direct))
			return true;

		return false;
	}
	CommandListType get_best_cmd_type(TextureLayout layout)
	{
		//if(layout==TextureLayout::COPY_QUEUE) return CommandListType::COPY;


		static const TextureLayout layout_direct = TextureLayout::DEPTH_STENCIL_WRITE | TextureLayout::RENDER_TARGET;
		if (check(layout & layout_direct))
			return CommandListType::DIRECT;



		return CommandListType::COMPUTE;

	}
	CommandListType ResourceState::get_best_cmd_type() const
	{


		if (*this == ResourceStates::NO_ACCESS)
			return CommandListType::COPY;

		const   ResourceState copy_source_2 = { BarrierSync::COPY, BarrierAccess::COPY_SOURCE, TextureLayout::COPY_QUEUE };
		const   ResourceState copy_dest_2 = { BarrierSync::COPY, BarrierAccess::COPY_DEST, TextureLayout::COPY_QUEUE };

		if (*this == copy_source_2 || *this == copy_dest_2)
			return CommandListType::COPY;


		static const BarrierAccess access_direct = BarrierAccess::RENDER_TARGET | BarrierAccess::DEPTH_STENCIL_WRITE;//| BarrierAccess::UNORDERED_ACCESS| BarrierAccess::RAYTRACING_ACCELERATION_STRUCTURE_WRITE;
		if (check(access & access_direct))
			return CommandListType::DIRECT;

		static const TextureLayout layout_direct = TextureLayout::DEPTH_STENCIL_WRITE | TextureLayout::RENDER_TARGET;
		if (check(layout & layout_direct))
			return CommandListType::DIRECT;

		static const BarrierSync sync_direct = BarrierSync::INDEX_INPUT | BarrierSync::VERTEX_SHADING | BarrierSync::PIXEL_SHADING | BarrierSync::DEPTH_STENCIL | BarrierSync::RENDER_TARGET;
		if (check(operation & sync_direct))
			return CommandListType::DIRECT;

		// Nothing above found a real DIRECT-only requirement, so this state
		// carries no list-type constraint. COPY rather than the COMPUTE default
		// below, because COPY is compatible with every queue -- this has to be
		// usable as a barrier's "before" wherever it lands.
		if (check(operation & BarrierSync::ALL))
			return CommandListType::COPY;





		return CommandListType::COMPUTE;

	}


	bool ResourceState::is_no_access() const
	{
		if (check(operation & BarrierSync::NONE))
		{

			return true;

		}



		if (check(access & BarrierAccess::NO_ACCESS))
		{

			return true;

		}

		return false;
	}

	bool ResourceState::is_valid(ResourceType type) const
	{
		if (check(operation & BarrierSync::COPY))
		{
			
			bool is_read = check(layout & TextureLayout::COPY_QUEUE)||(check(layout & TextureLayout::COPY_SOURCE) && check(access & BarrierAccess::COPY_SOURCE));
			bool is_write =  check(layout & TextureLayout::COPY_QUEUE)||(check(layout & TextureLayout::COPY_DEST) && check(access & BarrierAccess::COPY_DEST));
			if (!is_read && !is_write)	 return false;

		}



		if (check(access & BarrierAccess::SHADER_RESOURCE))
		{

			if ((layout != TextureLayout::NONE && layout != TextureLayout::UNDEFINED) && !check(layout & TextureLayout::SHADER_RESOURCE))	 return false;

		}
		if (check(access & BarrierAccess::UNORDERED_ACCESS))
		{

			if ((layout != TextureLayout::NONE && layout != TextureLayout::UNDEFINED) && !check(layout & TextureLayout::UNORDERED_ACCESS))	 return false;

		}

		/*	if (check(access & BarrierAccess::SHADER_RESOURCE))
			{

				if (layout!=TextureLayout::NONE&&!check(layout & TextureLayout::SHADER_RESOURCE))	 return false;

			}			   */


		return true;
	}
	bool ResourceState::valid_begin() const
	{

		if (check(layout & TextureLayout::PRESENT)) return true;
		if (operation == BarrierSync::NONE) return false;
		if (access == BarrierAccess::NO_ACCESS) return false;


		if (check(layout & TextureLayout::NONE)) return false;
		return true;


	}

	ResourceState::ResourceState(BarrierSync s, BarrierAccess a, TextureLayout l) : operation(s), access(a), layout(l)
	{

	}

	TextureRangeLayout copyable_footprints(const TextureDesc& desc, uint first_subresource, uint count)
	{
		// D3D12_TEXTURE_DATA_PITCH_ALIGNMENT and D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT
		constexpr uint64 pitch_alignment = 256;
		constexpr uint64 placement_alignment = 512;

		TextureRangeLayout result;
		result.subresources.resize(count);
		uint64 offset = 0;
		uint64 end = 0;
		for (uint i = 0; i < count; i++)
		{
			const uint mip = desc.get_mip(first_subresource + i);
			const uint w = std::max(1u, desc.dimensions.x >> mip);
			const uint h = desc.is_1d() ? 1u : std::max(1u, desc.dimensions.y >> mip);
			const uint d = desc.is_3d() ? std::max(1u, desc.dimensions.z >> mip) : 1u;
			// Rounds a block-compressed mip smaller than a block up to one block, as the footprints do.
			const SurfaceInfo info = desc.format.surface_info({ w, h });

			auto& s = result.subresources[i];
			s.offset = offset;
			s.row_size = info.row_bytes;
			s.row_pitch = static_cast<uint>(math::align_up(static_cast<uint64>(info.row_bytes), pitch_alignment));
			s.rows = info.num_rows;
			s.depth = d;
			s.slice_pitch = uint64(s.row_pitch) * s.rows;

			end = offset + s.slice_pitch * (s.depth - 1) + uint64(s.row_pitch) * (s.rows - 1) + s.row_size;
			offset = math::align_up(end, placement_alignment);
		}
		result.total_size = end;
		return result;
	}
	namespace ResourceStates {

		const  ResourceState INDEX_BUFFER = { BarrierSync::INDEX_INPUT, BarrierAccess::INDEX_BUFFER, TextureLayout::UNDEFINED };

		const   ResourceState COPY_SOURCE = { BarrierSync::COPY, BarrierAccess::COPY_SOURCE, TextureLayout::COPY_SOURCE };
		const   ResourceState COPY_DEST = { BarrierSync::COPY, BarrierAccess::COPY_DEST, TextureLayout::COPY_DEST };

		const  ResourceState SHADER_RESOURCE = { BarrierSync::ALL_SHADING, BarrierAccess::SHADER_RESOURCE, TextureLayout::SHADER_RESOURCE };

		const  ResourceState UNORDERED_ACCESS = { BarrierSync::ALL_SHADING, BarrierAccess::UNORDERED_ACCESS, TextureLayout::UNORDERED_ACCESS };
		const  ResourceState RAYTRACING_STRUCTURE = { BarrierSync::RAYTRACING, BarrierAccess::RAYTRACING_ACCELERATION_STRUCTURE_READ, TextureLayout::UNDEFINED };

		const  ResourceState RAYTRACING_STRUCTURE_WRITE = { BarrierSync::RAYTRACING, BarrierAccess::RAYTRACING_ACCELERATION_STRUCTURE_READ | BarrierAccess::RAYTRACING_ACCELERATION_STRUCTURE_WRITE, TextureLayout::UNDEFINED };
		const  ResourceState INDIRECT_ARGUMENT = { BarrierSync::EXECUTE_INDIRECT, BarrierAccess::INDIRECT_ARGUMENT, TextureLayout::UNDEFINED };

		const  ResourceState RENDER_TARGET = { BarrierSync::RENDER_TARGET, BarrierAccess::RENDER_TARGET, TextureLayout::RENDER_TARGET };
		const  ResourceState DEPTH_STENCIL = { BarrierSync::DEPTH_STENCIL, BarrierAccess::DEPTH_STENCIL_WRITE /*| BarrierAccess::DEPTH_STENCIL_READ*/,TextureLayout::DEPTH_STENCIL_WRITE | TextureLayout::DEPTH_STENCIL_READ };

		const  ResourceState NO_ACCESS = { BarrierSync::NONE, BarrierAccess::NO_ACCESS, TextureLayout::UNDEFINED };
		const  ResourceState UNKNOWN = { BarrierSync::NONE, BarrierAccess::NO_ACCESS, TextureLayout::UNDEFINED };


		//const   ResourceState COMMON = { BarrierSync::COPY, BarrierAccess::COPY_DEST, TextureLayout::COMMON };


	}
}