module HAL:Utils;

import :Resource;
import :Types;
import :Sampler;
import stl.core;
import d3d12;
import dxgi;
import wrl;
import Core;

CD3DX12_RESOURCE_DESC  to_native_1(const ResourceDesc& desc)
{
    if (desc.is_buffer())
    {
        auto buffer_desc = desc.as_buffer();
        return CD3DX12_RESOURCE_DESC::Buffer(buffer_desc.size_in_bytes, to_native(desc.flags));
    }
    else if (desc.is_texture())
    {
        auto texture_desc = desc.as_texture();

        if (texture_desc.is_1d())
        {
            return  CD3DX12_RESOURCE_DESC::Tex1D(to_native(texture_desc.format), texture_desc.dimensions.x, texture_desc.array_size, texture_desc.mip_levels, to_native(desc.flags));
        }

        if (texture_desc.is_2d())
        {
            return  CD3DX12_RESOURCE_DESC::Tex2D(to_native(texture_desc.format), texture_desc.dimensions.x, texture_desc.dimensions.y, texture_desc.array_size, texture_desc.mip_levels, 1, 0, to_native(desc.flags));
        }

        if (texture_desc.is_3d())
        {
            ASSERT(texture_desc.array_size == 1);
            return  CD3DX12_RESOURCE_DESC::Tex3D(to_native(texture_desc.format), texture_desc.dimensions.x, texture_desc.dimensions.y, texture_desc.dimensions.z, texture_desc.mip_levels, to_native(desc.flags));
        }
    }else if (desc.is_feedback())
    {
            ASSERT(false);

    }
    ASSERT(false);

    return CD3DX12_RESOURCE_DESC::Buffer(0, to_native(desc.flags));
}

CD3DX12_RESOURCE_DESC1  to_native(const ResourceDesc& desc)
{
    if (desc.is_buffer())
    {
        auto buffer_desc = desc.as_buffer();
        return CD3DX12_RESOURCE_DESC1 ::Buffer(buffer_desc.size_in_bytes, to_native(desc.flags));
    }
    else if (desc.is_texture())
    {
        auto texture_desc = desc.as_texture();

        if (texture_desc.is_1d())
        {
            return  CD3DX12_RESOURCE_DESC1 ::Tex1D(to_native(texture_desc.format), texture_desc.dimensions.x, texture_desc.array_size, texture_desc.mip_levels, to_native(desc.flags));
        }

        if (texture_desc.is_2d())
        {
            return  CD3DX12_RESOURCE_DESC1 ::Tex2D(to_native(texture_desc.format), texture_desc.dimensions.x, texture_desc.dimensions.y, texture_desc.array_size, texture_desc.mip_levels, 1, 0, to_native(desc.flags));
        }

        if (texture_desc.is_3d())
        {
            ASSERT(texture_desc.array_size == 1);
            return  CD3DX12_RESOURCE_DESC1 ::Tex3D(to_native(texture_desc.format), texture_desc.dimensions.x, texture_desc.dimensions.y, texture_desc.dimensions.z, texture_desc.mip_levels, to_native(desc.flags));
        }
    }else if (desc.is_feedback())
    {
            auto feedback_desc = desc.as_feedback();
            auto texture_desc = feedback_desc.texture->get_desc().as_texture();

        auto result = CD3DX12_RESOURCE_DESC1 ::Tex2D(DXGI_FORMAT_SAMPLER_FEEDBACK_MIN_MIP_OPAQUE, texture_desc.dimensions.x, texture_desc.dimensions.y, texture_desc.array_size, texture_desc.mip_levels, 1, 0, to_native(desc.flags));
        auto tiles= feedback_desc.texture->get_tiled_manager().get_tiles_count();

        auto res = uint2(4,4);

        while(res.x<tiles.x) res.x*=2;
        while(res.y<tiles.y) res.y*=2;

        result.SamplerFeedbackMipRegion = D3D12_MIP_REGION{res.x, res.y, 1 };

        return result;
    }
    ASSERT(false);

    return CD3DX12_RESOURCE_DESC1 ::Buffer(0, to_native(desc.flags));
}

D3D12_TEXTURE_ADDRESS_MODE to_native(TextureAddressMode mode)
{
    static constexpr D3D12_TEXTURE_ADDRESS_MODE natives[] =
    {
        D3D12_TEXTURE_ADDRESS_MODE_WRAP,
        D3D12_TEXTURE_ADDRESS_MODE_MIRROR,
        D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        D3D12_TEXTURE_ADDRESS_MODE_BORDER,
        D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE
    };

    return natives[static_cast<uint>(mode)];
}

D3D12_PRIMITIVE_TOPOLOGY_TYPE to_native(PrimitiveTopologyType topology)
{
    static constexpr D3D12_PRIMITIVE_TOPOLOGY_TYPE natives[] =
    {
        D3D12_PRIMITIVE_TOPOLOGY_TYPE_UNDEFINED,
        D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT,
        D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE,
        D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
        D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH
    };

    return natives[static_cast<uint>(topology)];
}

D3D12_COMPARISON_FUNC to_native(ComparisonFunc mode)
{
    static constexpr D3D12_COMPARISON_FUNC natives[] =
    {
        D3D12_COMPARISON_FUNC_NEVER,
        D3D12_COMPARISON_FUNC_LESS,
        D3D12_COMPARISON_FUNC_EQUAL,
        D3D12_COMPARISON_FUNC_LESS_EQUAL,
        D3D12_COMPARISON_FUNC_GREATER,
        D3D12_COMPARISON_FUNC_NOT_EQUAL,
        D3D12_COMPARISON_FUNC_GREATER_EQUAL,
        D3D12_COMPARISON_FUNC_ALWAYS,

        D3D12_COMPARISON_FUNC_NEVER,
        D3D12_COMPARISON_FUNC_NEVER,
        D3D12_COMPARISON_FUNC_NEVER,
    };

    return natives[static_cast<uint>(mode)];
}

D3D12_FILTER to_native(Filter min, Filter mag, Filter mip, ComparisonFunc func)
{
    static constexpr D3D12_FILTER natives[] =
    {
        D3D12_FILTER_MIN_MAG_MIP_POINT,
        D3D12_FILTER_MIN_MAG_POINT_MIP_LINEAR,
        D3D12_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT,
        D3D12_FILTER_MIN_POINT_MAG_MIP_LINEAR,
        D3D12_FILTER_MIN_LINEAR_MAG_MIP_POINT,
        D3D12_FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR,
        D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT,
        D3D12_FILTER_MIN_MAG_MIP_LINEAR,
        D3D12_FILTER_ANISOTROPIC,
        D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT,
        D3D12_FILTER_COMPARISON_MIN_MAG_POINT_MIP_LINEAR,
        D3D12_FILTER_COMPARISON_MIN_POINT_MAG_LINEAR_MIP_POINT,
        D3D12_FILTER_COMPARISON_MIN_POINT_MAG_MIP_LINEAR,
        D3D12_FILTER_COMPARISON_MIN_LINEAR_MAG_MIP_POINT,
        D3D12_FILTER_COMPARISON_MIN_LINEAR_MAG_POINT_MIP_LINEAR,
        D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT,
        D3D12_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR,
        D3D12_FILTER_COMPARISON_ANISOTROPIC,
        D3D12_FILTER_MINIMUM_MIN_MAG_MIP_POINT,
        D3D12_FILTER_MINIMUM_MIN_MAG_POINT_MIP_LINEAR,
        D3D12_FILTER_MINIMUM_MIN_POINT_MAG_LINEAR_MIP_POINT,
        D3D12_FILTER_MINIMUM_MIN_POINT_MAG_MIP_LINEAR,
        D3D12_FILTER_MINIMUM_MIN_LINEAR_MAG_MIP_POINT,
        D3D12_FILTER_MINIMUM_MIN_LINEAR_MAG_POINT_MIP_LINEAR,
        D3D12_FILTER_MINIMUM_MIN_MAG_LINEAR_MIP_POINT,
        D3D12_FILTER_MINIMUM_MIN_MAG_MIP_LINEAR,
        D3D12_FILTER_MINIMUM_ANISOTROPIC,
        D3D12_FILTER_MAXIMUM_MIN_MAG_MIP_POINT,
        D3D12_FILTER_MAXIMUM_MIN_MAG_POINT_MIP_LINEAR,
        D3D12_FILTER_MAXIMUM_MIN_POINT_MAG_LINEAR_MIP_POINT,
        D3D12_FILTER_MAXIMUM_MIN_POINT_MAG_MIP_LINEAR,
        D3D12_FILTER_MAXIMUM_MIN_LINEAR_MAG_MIP_POINT,
        D3D12_FILTER_MAXIMUM_MIN_LINEAR_MAG_POINT_MIP_LINEAR,
        D3D12_FILTER_MAXIMUM_MIN_MAG_LINEAR_MIP_POINT,
        D3D12_FILTER_MAXIMUM_MIN_MAG_MIP_LINEAR,
        D3D12_FILTER_MAXIMUM_ANISOTROPIC
    };

    uint index = static_cast<uint>(mip) + 4 * static_cast<uint>(min) + 2 * static_cast<uint>(mag);
    if (min == Filter::ANISOTROPIC)
        index = 8;

    if (func == ComparisonFunc::MIN)
    {
        index += 17;
    }
    else if (func == ComparisonFunc::MAX)
    {
        index += 25;
    }
    else if (func != ComparisonFunc::NONE)
    {
        index += 9;
    }

    return natives[index];
}

D3D12_SAMPLER_DESC to_native(const SamplerDesc& desc)
{
    D3D12_SAMPLER_DESC result;

    result.Filter = to_native(desc.min_filter, desc.mag_filter, desc.mip_filter, desc.comparison_func);

    result.ComparisonFunc = to_native(desc.comparison_func);
    result.AddressU = to_native(desc.address_u);
    result.AddressW = to_native(desc.address_w);
    result.AddressV = to_native(desc.address_v);

    result.BorderColor[0] = desc.border_color.x;
    result.BorderColor[1] = desc.border_color.y;
    result.BorderColor[2] = desc.border_color.z;
    result.BorderColor[3] = desc.border_color.w;

    result.MaxAnisotropy = desc.max_anisotropy;
    result.MipLODBias = desc.mip_lod_bias;
    result.MinLOD = desc.min_lod;
    result.MaxLOD = desc.max_lod;

    return result;
}

D3D12_COMMAND_LIST_TYPE to_native(CommandListType type)
{
    static constexpr D3D12_COMMAND_LIST_TYPE natives[] =
    {
        D3D12_COMMAND_LIST_TYPE_DIRECT,
        D3D12_COMMAND_LIST_TYPE_COMPUTE,
        D3D12_COMMAND_LIST_TYPE_COPY,
        D3D12_COMMAND_LIST_TYPE_COMPUTE,
        D3D12_COMMAND_LIST_TYPE_COMPUTE
    };

    return natives[static_cast<uint>(type)];
}

D3D12_HEAP_TYPE to_native(HeapType type)
{
    static constexpr D3D12_HEAP_TYPE natives[] =
    {
        D3D12_HEAP_TYPE_DEFAULT,
        D3D12_HEAP_TYPE_UPLOAD,
        D3D12_HEAP_TYPE_READBACK
    };

    return natives[static_cast<uint>(type)];
}

HeapType from_native(D3D12_HEAP_TYPE type)
{
    static constexpr HeapType natives[] =
    {
        HeapType::DEFAULT, //unused
        HeapType::DEFAULT,
        HeapType::UPLOAD,
        HeapType::READBACK,
        HeapType::RESERVED
    };

    return natives[static_cast<uint>(type)];
}

D3D12_HEAP_FLAGS to_native(HeapFlags flags)
{
    static constexpr D3D12_HEAP_FLAGS  natives[] =
    {
        D3D12_HEAP_FLAG_NONE ,
        D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS,
        D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES,
        D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES
    };

    return natives[static_cast<uint>(flags)];
}

D3D12_DESCRIPTOR_HEAP_FLAGS to_native(DescriptorHeapFlags flags)
{
    static constexpr D3D12_DESCRIPTOR_HEAP_FLAGS natives[] =
    {
        D3D12_DESCRIPTOR_HEAP_FLAGS::D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
        D3D12_DESCRIPTOR_HEAP_FLAGS::D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,
    };

    return natives[static_cast<uint>(flags)];
}

D3D12_DESCRIPTOR_HEAP_TYPE to_native(DescriptorHeapType type)
{
    static constexpr D3D12_DESCRIPTOR_HEAP_TYPE natives[] =
    {
        D3D12_DESCRIPTOR_HEAP_TYPE::D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
        D3D12_DESCRIPTOR_HEAP_TYPE::D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER,
        D3D12_DESCRIPTOR_HEAP_TYPE::D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
        D3D12_DESCRIPTOR_HEAP_TYPE::D3D12_DESCRIPTOR_HEAP_TYPE_DSV
    };

    return natives[static_cast<uint>(type)];
}

D3D12_CULL_MODE to_native(CullMode mode)
{
    static constexpr D3D12_CULL_MODE natives[] =
    {
        D3D12_CULL_MODE::D3D12_CULL_MODE_NONE,
        D3D12_CULL_MODE::D3D12_CULL_MODE_BACK,
        D3D12_CULL_MODE::D3D12_CULL_MODE_FRONT
    };

    return natives[static_cast<uint>(mode)];
}

D3D12_FILL_MODE to_native(FillMode mode)
{
    static constexpr D3D12_FILL_MODE natives[] =
    {
        D3D12_FILL_MODE::D3D12_FILL_MODE_WIREFRAME,
        D3D12_FILL_MODE::D3D12_FILL_MODE_SOLID
    };

    return natives[static_cast<uint>(mode)];
}

D3D12_BLEND to_native(Blend blend)
{
    static constexpr D3D12_BLEND natives[] =
    {
        D3D12_BLEND::D3D12_BLEND_ZERO,
        D3D12_BLEND::D3D12_BLEND_ONE,
        D3D12_BLEND::D3D12_BLEND_SRC_COLOR,
        D3D12_BLEND::D3D12_BLEND_INV_SRC_COLOR,
        D3D12_BLEND::D3D12_BLEND_SRC_ALPHA,
        D3D12_BLEND::D3D12_BLEND_INV_SRC_ALPHA,
        D3D12_BLEND::D3D12_BLEND_DEST_ALPHA,
        D3D12_BLEND::D3D12_BLEND_INV_DEST_ALPHA,
        D3D12_BLEND::D3D12_BLEND_DEST_COLOR,
        D3D12_BLEND::D3D12_BLEND_INV_DEST_COLOR,
        D3D12_BLEND::D3D12_BLEND_SRC_ALPHA_SAT,
        D3D12_BLEND::D3D12_BLEND_BLEND_FACTOR,
        D3D12_BLEND::D3D12_BLEND_INV_BLEND_FACTOR,
        D3D12_BLEND::D3D12_BLEND_SRC1_COLOR,
        D3D12_BLEND::D3D12_BLEND_INV_SRC1_COLOR,
        D3D12_BLEND::D3D12_BLEND_SRC1_ALPHA,
        D3D12_BLEND::D3D12_BLEND_INV_SRC1_ALPHA
    };

    return natives[static_cast<uint>(blend)];
}

D3D12_STENCIL_OP to_native(StencilOp mode)
{
    static constexpr D3D12_STENCIL_OP natives[] =
    {
        D3D12_STENCIL_OP::D3D12_STENCIL_OP_KEEP,
        D3D12_STENCIL_OP::D3D12_STENCIL_OP_ZERO,
        D3D12_STENCIL_OP::D3D12_STENCIL_OP_REPLACE,
        D3D12_STENCIL_OP::D3D12_STENCIL_OP_INCR_SAT,
        D3D12_STENCIL_OP::D3D12_STENCIL_OP_DECR_SAT,
        D3D12_STENCIL_OP::D3D12_STENCIL_OP_INVERT,
        D3D12_STENCIL_OP::D3D12_STENCIL_OP_INCR,
        D3D12_STENCIL_OP::D3D12_STENCIL_OP_DECR,
    };

    return natives[static_cast<uint>(mode)];
}

D3D12_DEPTH_STENCILOP_DESC to_native(StencilDesc desc)
{
    D3D12_DEPTH_STENCILOP_DESC result;
    result.StencilFailOp = to_native(desc.stencil_fail_op);
    result.StencilDepthFailOp = to_native(desc.stencil_depth_fail_op);
    result.StencilPassOp = to_native(desc.stencil_pass_op);
    result.StencilFunc = to_native(desc.stencil_func);

    return result;
}

D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS to_native(RaytracingBuildFlags flags)
{
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS result = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS::D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_NONE;

    if (check(flags & RaytracingBuildFlags::ALLOW_UPDATE))result |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS::D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
    if (check(flags & RaytracingBuildFlags::ALLOW_COMPACTION))result |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS::D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION;
    if (check(flags & RaytracingBuildFlags::PREFER_FAST_TRACE))result |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS::D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    if (check(flags & RaytracingBuildFlags::PREFER_FAST_BUILD))result |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS::D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
    if (check(flags & RaytracingBuildFlags::MINIMIZE_MEMORY))result |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS::D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_MINIMIZE_MEMORY;
    if (check(flags & RaytracingBuildFlags::PERFORM_UPDATE))result |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS::D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;

    return result;
}

DXGI_FORMAT to_native(Format format)
{
    static const DXGI_FORMAT ar[] = {
    DXGI_FORMAT_UNKNOWN,
    DXGI_FORMAT_R32G32B32A32_TYPELESS,
    DXGI_FORMAT_R32G32B32A32_FLOAT,
    DXGI_FORMAT_R32G32B32A32_UINT,
    DXGI_FORMAT_R32G32B32A32_SINT,
    DXGI_FORMAT_R32G32B32_TYPELESS,
    DXGI_FORMAT_R32G32B32_FLOAT,
    DXGI_FORMAT_R32G32B32_UINT,
    DXGI_FORMAT_R32G32B32_SINT,
    DXGI_FORMAT_R16G16B16A16_TYPELESS,
    DXGI_FORMAT_R16G16B16A16_FLOAT,
    DXGI_FORMAT_R16G16B16A16_UNORM,
    DXGI_FORMAT_R16G16B16A16_UINT,
    DXGI_FORMAT_R16G16B16A16_SNORM,
    DXGI_FORMAT_R16G16B16A16_SINT,
    DXGI_FORMAT_R32G32_TYPELESS,
    DXGI_FORMAT_R32G32_FLOAT,
    DXGI_FORMAT_R32G32_UINT,
    DXGI_FORMAT_R32G32_SINT,
    DXGI_FORMAT_R32G8X24_TYPELESS,
    DXGI_FORMAT_D32_FLOAT_S8X24_UINT,
    DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS,
    DXGI_FORMAT_X32_TYPELESS_G8X24_UINT,
    DXGI_FORMAT_R10G10B10A2_TYPELESS,
    DXGI_FORMAT_R10G10B10A2_UNORM,
    DXGI_FORMAT_R10G10B10A2_UINT,
    DXGI_FORMAT_R11G11B10_FLOAT,
    DXGI_FORMAT_R8G8B8A8_TYPELESS,
    DXGI_FORMAT_R8G8B8A8_UNORM,
    DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
    DXGI_FORMAT_R8G8B8A8_UINT,
    DXGI_FORMAT_R8G8B8A8_SNORM,
    DXGI_FORMAT_R8G8B8A8_SINT,
    DXGI_FORMAT_R16G16_TYPELESS,
    DXGI_FORMAT_R16G16_FLOAT,
    DXGI_FORMAT_R16G16_UNORM,
    DXGI_FORMAT_R16G16_UINT,
    DXGI_FORMAT_R16G16_SNORM,
    DXGI_FORMAT_R16G16_SINT,
    DXGI_FORMAT_R32_TYPELESS,
    DXGI_FORMAT_D32_FLOAT,
    DXGI_FORMAT_R32_FLOAT,
    DXGI_FORMAT_R32_UINT,
    DXGI_FORMAT_R32_SINT,
    DXGI_FORMAT_R24G8_TYPELESS,
    DXGI_FORMAT_D24_UNORM_S8_UINT,
    DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
    DXGI_FORMAT_X24_TYPELESS_G8_UINT,
    DXGI_FORMAT_R8G8_TYPELESS,
    DXGI_FORMAT_R8G8_UNORM,
    DXGI_FORMAT_R8G8_UINT,
    DXGI_FORMAT_R8G8_SNORM,
    DXGI_FORMAT_R8G8_SINT,
    DXGI_FORMAT_R16_TYPELESS,
    DXGI_FORMAT_R16_FLOAT,
    DXGI_FORMAT_D16_UNORM,
    DXGI_FORMAT_R16_UNORM,
    DXGI_FORMAT_R16_UINT,
    DXGI_FORMAT_R16_SNORM,
    DXGI_FORMAT_R16_SINT,
    DXGI_FORMAT_R8_TYPELESS,
    DXGI_FORMAT_R8_UNORM,
    DXGI_FORMAT_R8_UINT,
    DXGI_FORMAT_R8_SNORM,
    DXGI_FORMAT_R8_SINT,
    DXGI_FORMAT_A8_UNORM,
    DXGI_FORMAT_R1_UNORM,
    DXGI_FORMAT_R9G9B9E5_SHAREDEXP,
    DXGI_FORMAT_R8G8_B8G8_UNORM,
    DXGI_FORMAT_G8R8_G8B8_UNORM,
    DXGI_FORMAT_BC1_TYPELESS,
    DXGI_FORMAT_BC1_UNORM,
    DXGI_FORMAT_BC1_UNORM_SRGB,
    DXGI_FORMAT_BC2_TYPELESS,
    DXGI_FORMAT_BC2_UNORM,
    DXGI_FORMAT_BC2_UNORM_SRGB,
    DXGI_FORMAT_BC3_TYPELESS,
    DXGI_FORMAT_BC3_UNORM,
    DXGI_FORMAT_BC3_UNORM_SRGB,
    DXGI_FORMAT_BC4_TYPELESS,
    DXGI_FORMAT_BC4_UNORM,
    DXGI_FORMAT_BC4_SNORM,
    DXGI_FORMAT_BC5_TYPELESS,
    DXGI_FORMAT_BC5_UNORM,
    DXGI_FORMAT_BC5_SNORM,
    DXGI_FORMAT_B5G6R5_UNORM,
    DXGI_FORMAT_B5G5R5A1_UNORM,
    DXGI_FORMAT_B8G8R8A8_UNORM,
    DXGI_FORMAT_B8G8R8X8_UNORM,
    DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM,
    DXGI_FORMAT_B8G8R8A8_TYPELESS,
    DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,
    DXGI_FORMAT_B8G8R8X8_TYPELESS,
    DXGI_FORMAT_B8G8R8X8_UNORM_SRGB,
    DXGI_FORMAT_BC6H_TYPELESS,
    DXGI_FORMAT_BC6H_UF16,
    DXGI_FORMAT_BC6H_SF16,
    DXGI_FORMAT_BC7_TYPELESS,
    DXGI_FORMAT_BC7_UNORM,
    DXGI_FORMAT_BC7_UNORM_SRGB };

    return ar[format.get_native()];
}

Format from_native(DXGI_FORMAT format)
{
    if (format == DXGI_FORMAT_UNKNOWN)  return Format::UNKNOWN;
    if (format == DXGI_FORMAT_R32G32B32A32_TYPELESS)  return Format::R32G32B32A32_TYPELESS;
    if (format == DXGI_FORMAT_R32G32B32A32_FLOAT)  return Format::R32G32B32A32_FLOAT;
    if (format == DXGI_FORMAT_R32G32B32A32_UINT)  return Format::R32G32B32A32_UINT;
    if (format == DXGI_FORMAT_R32G32B32A32_SINT)  return Format::R32G32B32A32_SINT;
    if (format == DXGI_FORMAT_R32G32B32_TYPELESS)  return Format::R32G32B32_TYPELESS;
    if (format == DXGI_FORMAT_R32G32B32_FLOAT)  return Format::R32G32B32_FLOAT;
    if (format == DXGI_FORMAT_R32G32B32_UINT)  return Format::R32G32B32_UINT;
    if (format == DXGI_FORMAT_R32G32B32_SINT)  return Format::R32G32B32_SINT;
    if (format == DXGI_FORMAT_R16G16B16A16_TYPELESS)  return Format::R16G16B16A16_TYPELESS;
    if (format == DXGI_FORMAT_R16G16B16A16_FLOAT)  return Format::R16G16B16A16_FLOAT;
    if (format == DXGI_FORMAT_R16G16B16A16_UNORM)  return Format::R16G16B16A16_UNORM;
    if (format == DXGI_FORMAT_R16G16B16A16_UINT)  return Format::R16G16B16A16_UINT;
    if (format == DXGI_FORMAT_R16G16B16A16_SNORM)  return Format::R16G16B16A16_SNORM;
    if (format == DXGI_FORMAT_R16G16B16A16_SINT)  return Format::R16G16B16A16_SINT;
    if (format == DXGI_FORMAT_R32G32_TYPELESS)  return Format::R32G32_TYPELESS;
    if (format == DXGI_FORMAT_R32G32_FLOAT)  return Format::R32G32_FLOAT;
    if (format == DXGI_FORMAT_R32G32_UINT)  return Format::R32G32_UINT;
    if (format == DXGI_FORMAT_R32G32_SINT)  return Format::R32G32_SINT;
    if (format == DXGI_FORMAT_R32G8X24_TYPELESS)  return Format::R32G8X24_TYPELESS;
    if (format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT)  return Format::D32_FLOAT_S8X24_UINT;
    if (format == DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS)  return Format::R32_FLOAT_X8X24_TYPELESS;
    if (format == DXGI_FORMAT_X32_TYPELESS_G8X24_UINT)  return Format::X32_TYPELESS_G8X24_UINT;
    if (format == DXGI_FORMAT_R10G10B10A2_TYPELESS)  return Format::R10G10B10A2_TYPELESS;
    if (format == DXGI_FORMAT_R10G10B10A2_UNORM)  return Format::R10G10B10A2_UNORM;
    if (format == DXGI_FORMAT_R10G10B10A2_UINT)  return Format::R10G10B10A2_UINT;
    if (format == DXGI_FORMAT_R11G11B10_FLOAT)  return Format::R11G11B10_FLOAT;
    if (format == DXGI_FORMAT_R8G8B8A8_TYPELESS)  return Format::R8G8B8A8_TYPELESS;
    if (format == DXGI_FORMAT_R8G8B8A8_UNORM)  return Format::R8G8B8A8_UNORM;
    if (format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)  return Format::R8G8B8A8_UNORM_SRGB;
    if (format == DXGI_FORMAT_R8G8B8A8_UINT)  return Format::R8G8B8A8_UINT;
    if (format == DXGI_FORMAT_R8G8B8A8_SNORM)  return Format::R8G8B8A8_SNORM;
    if (format == DXGI_FORMAT_R8G8B8A8_SINT)  return Format::R8G8B8A8_SINT;
    if (format == DXGI_FORMAT_R16G16_TYPELESS)  return Format::R16G16_TYPELESS;
    if (format == DXGI_FORMAT_R16G16_FLOAT)  return Format::R16G16_FLOAT;
    if (format == DXGI_FORMAT_R16G16_UNORM)  return Format::R16G16_UNORM;
    if (format == DXGI_FORMAT_R16G16_UINT)  return Format::R16G16_UINT;
    if (format == DXGI_FORMAT_R16G16_SNORM)  return Format::R16G16_SNORM;
    if (format == DXGI_FORMAT_R16G16_SINT)  return Format::R16G16_SINT;
    if (format == DXGI_FORMAT_R32_TYPELESS)  return Format::R32_TYPELESS;
    if (format == DXGI_FORMAT_D32_FLOAT)  return Format::D32_FLOAT;
    if (format == DXGI_FORMAT_R32_FLOAT)  return Format::R32_FLOAT;
    if (format == DXGI_FORMAT_R32_UINT)  return Format::R32_UINT;
    if (format == DXGI_FORMAT_R32_SINT)  return Format::R32_SINT;
    if (format == DXGI_FORMAT_R24G8_TYPELESS)  return Format::R24G8_TYPELESS;
    if (format == DXGI_FORMAT_D24_UNORM_S8_UINT)  return Format::D24_UNORM_S8_UINT;
    if (format == DXGI_FORMAT_R24_UNORM_X8_TYPELESS)  return Format::R24_UNORM_X8_TYPELESS;
    if (format == DXGI_FORMAT_X24_TYPELESS_G8_UINT)  return Format::X24_TYPELESS_G8_UINT;
    if (format == DXGI_FORMAT_R8G8_TYPELESS)  return Format::R8G8_TYPELESS;
    if (format == DXGI_FORMAT_R8G8_UNORM)  return Format::R8G8_UNORM;
    if (format == DXGI_FORMAT_R8G8_UINT)  return Format::R8G8_UINT;
    if (format == DXGI_FORMAT_R8G8_SNORM)  return Format::R8G8_SNORM;
    if (format == DXGI_FORMAT_R8G8_SINT)  return Format::R8G8_SINT;
    if (format == DXGI_FORMAT_R16_TYPELESS)  return Format::R16_TYPELESS;
    if (format == DXGI_FORMAT_R16_FLOAT)  return Format::R16_FLOAT;
    if (format == DXGI_FORMAT_D16_UNORM)  return Format::D16_UNORM;
    if (format == DXGI_FORMAT_R16_UNORM)  return Format::R16_UNORM;
    if (format == DXGI_FORMAT_R16_UINT)  return Format::R16_UINT;
    if (format == DXGI_FORMAT_R16_SNORM)  return Format::R16_SNORM;
    if (format == DXGI_FORMAT_R16_SINT)  return Format::R16_SINT;
    if (format == DXGI_FORMAT_R8_TYPELESS)  return Format::R8_TYPELESS;
    if (format == DXGI_FORMAT_R8_UNORM)  return Format::R8_UNORM;
    if (format == DXGI_FORMAT_R8_UINT)  return Format::R8_UINT;
    if (format == DXGI_FORMAT_R8_SNORM)  return Format::R8_SNORM;
    if (format == DXGI_FORMAT_R8_SINT)  return Format::R8_SINT;
    if (format == DXGI_FORMAT_A8_UNORM)  return Format::A8_UNORM;
    if (format == DXGI_FORMAT_R1_UNORM)  return Format::R1_UNORM;
    if (format == DXGI_FORMAT_R9G9B9E5_SHAREDEXP)  return Format::R9G9B9E5_SHAREDEXP;
    if (format == DXGI_FORMAT_R8G8_B8G8_UNORM)  return Format::R8G8_B8G8_UNORM;
    if (format == DXGI_FORMAT_G8R8_G8B8_UNORM)  return Format::G8R8_G8B8_UNORM;
    if (format == DXGI_FORMAT_BC1_TYPELESS)  return Format::BC1_TYPELESS;
    if (format == DXGI_FORMAT_BC1_UNORM)  return Format::BC1_UNORM;
    if (format == DXGI_FORMAT_BC1_UNORM_SRGB)  return Format::BC1_UNORM_SRGB;
    if (format == DXGI_FORMAT_BC2_TYPELESS)  return Format::BC2_TYPELESS;
    if (format == DXGI_FORMAT_BC2_UNORM)  return Format::BC2_UNORM;
    if (format == DXGI_FORMAT_BC2_UNORM_SRGB)  return Format::BC2_UNORM_SRGB;
    if (format == DXGI_FORMAT_BC3_TYPELESS)  return Format::BC3_TYPELESS;
    if (format == DXGI_FORMAT_BC3_UNORM)  return Format::BC3_UNORM;
    if (format == DXGI_FORMAT_BC3_UNORM_SRGB)  return Format::BC3_UNORM_SRGB;
    if (format == DXGI_FORMAT_BC4_TYPELESS)  return Format::BC4_TYPELESS;
    if (format == DXGI_FORMAT_BC4_UNORM)  return Format::BC4_UNORM;
    if (format == DXGI_FORMAT_BC4_SNORM)  return Format::BC4_SNORM;
    if (format == DXGI_FORMAT_BC5_TYPELESS)  return Format::BC5_TYPELESS;
    if (format == DXGI_FORMAT_BC5_UNORM)  return Format::BC5_UNORM;
    if (format == DXGI_FORMAT_BC5_SNORM)  return Format::BC5_SNORM;
    if (format == DXGI_FORMAT_B5G6R5_UNORM)  return Format::B5G6R5_UNORM;
    if (format == DXGI_FORMAT_B5G5R5A1_UNORM)  return Format::B5G5R5A1_UNORM;
    if (format == DXGI_FORMAT_B8G8R8A8_UNORM)  return Format::B8G8R8A8_UNORM;
    if (format == DXGI_FORMAT_B8G8R8X8_UNORM)  return Format::B8G8R8X8_UNORM;
    if (format == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM)  return Format::R10G10B10_XR_BIAS_A2_UNORM;
    if (format == DXGI_FORMAT_B8G8R8A8_TYPELESS)  return Format::B8G8R8A8_TYPELESS;
    if (format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)  return Format::B8G8R8A8_UNORM_SRGB;
    if (format == DXGI_FORMAT_B8G8R8X8_TYPELESS)  return Format::B8G8R8X8_TYPELESS;
    if (format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB)  return Format::B8G8R8X8_UNORM_SRGB;
    if (format == DXGI_FORMAT_BC6H_TYPELESS)  return Format::BC6H_TYPELESS;
    if (format == DXGI_FORMAT_BC6H_UF16)  return Format::BC6H_UF16;
    if (format == DXGI_FORMAT_BC6H_SF16)  return Format::BC6H_SF16;
    if (format == DXGI_FORMAT_BC7_TYPELESS)  return Format::BC7_TYPELESS;
    if (format == DXGI_FORMAT_BC7_UNORM)  return Format::BC7_UNORM;
    if (format == DXGI_FORMAT_BC7_UNORM_SRGB)  return Format::BC7_UNORM_SRGB;

    if (format == DXGI_FORMAT_SAMPLER_FEEDBACK_MIN_MIP_OPAQUE)  return Format::UNKNOWN;

    ASSERT(false);
    return Format::UNKNOWN;
}

D3D12_DESCRIPTOR_RANGE_TYPE to_native(DescriptorRange range)
{
    static constexpr D3D12_DESCRIPTOR_RANGE_TYPE natives[] =
    {
        D3D12_DESCRIPTOR_RANGE_TYPE_SRV ,
        D3D12_DESCRIPTOR_RANGE_TYPE_UAV,
        D3D12_DESCRIPTOR_RANGE_TYPE_CBV ,
        D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER
    };

    return natives[static_cast<uint>(range)];
}

D3D12_SHADER_VISIBILITY to_native(ShaderVisibility visibility)
{
    static constexpr D3D12_SHADER_VISIBILITY natives[] =
    {
        D3D12_SHADER_VISIBILITY_ALL,
        D3D12_SHADER_VISIBILITY_VERTEX,
        D3D12_SHADER_VISIBILITY_HULL,
        D3D12_SHADER_VISIBILITY_DOMAIN,
        D3D12_SHADER_VISIBILITY_GEOMETRY,
        D3D12_SHADER_VISIBILITY_PIXEL,
        D3D12_SHADER_VISIBILITY_AMPLIFICATION,
        D3D12_SHADER_VISIBILITY_MESH
    };

    return natives[static_cast<uint>(visibility)];
}

D3D12_BARRIER_LAYOUT to_native(TextureLayout layout)
{
    if (layout == TextureLayout::UNDEFINED) return  D3D12_BARRIER_LAYOUT_UNDEFINED;
    if (check(layout & TextureLayout::COPY_QUEUE)) return  D3D12_BARRIER_LAYOUT_COMMON;

    TextureLayout GEN_READ = TextureLayout::SHADER_RESOURCE | TextureLayout::COPY_SOURCE;

    if ((layout & GEN_READ) == GEN_READ) return D3D12_BARRIER_LAYOUT_GENERIC_READ;
    if (check(layout & TextureLayout::DEPTH_STENCIL_WRITE)) return D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE;

    if (layout == TextureLayout::NONE) return D3D12_BARRIER_LAYOUT_COMMON;
    if (layout == TextureLayout::PRESENT) return D3D12_BARRIER_LAYOUT_PRESENT;
    if (layout == TextureLayout::RENDER_TARGET) return D3D12_BARRIER_LAYOUT_RENDER_TARGET;
    if (layout == TextureLayout::UNORDERED_ACCESS) return D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS;
    if (layout == TextureLayout::DEPTH_STENCIL_WRITE) return D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE;
    if (layout == TextureLayout::DEPTH_STENCIL_READ) return D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_READ;
    if (layout == TextureLayout::SHADER_RESOURCE) return D3D12_BARRIER_LAYOUT_SHADER_RESOURCE;
    if (layout == TextureLayout::COPY_SOURCE)return D3D12_BARRIER_LAYOUT_COPY_SOURCE;
    if (layout == TextureLayout::COPY_DEST) return D3D12_BARRIER_LAYOUT_COPY_DEST;

    ASSERT(false);
    return D3D12_BARRIER_LAYOUT_UNDEFINED;
}

uint32_t to_native_resource_state(TextureLayout layout)
{
    if (check(layout & TextureLayout::COPY_QUEUE)) return D3D12_RESOURCE_STATE_COMMON;

    TextureLayout GEN_READ = TextureLayout::SHADER_RESOURCE | TextureLayout::COPY_SOURCE;

    if ((layout & GEN_READ) == GEN_READ) return D3D12_RESOURCE_STATE_GENERIC_READ;
    if (check(layout & TextureLayout::DEPTH_STENCIL_WRITE)) return D3D12_RESOURCE_STATE_DEPTH_WRITE;

    if (layout == TextureLayout::NONE) return D3D12_RESOURCE_STATE_COMMON;
    if (layout == TextureLayout::PRESENT) return D3D12_RESOURCE_STATE_COMMON; // == D3D12_RESOURCE_STATE_PRESENT, both 0
    if (layout == TextureLayout::RENDER_TARGET) return D3D12_RESOURCE_STATE_RENDER_TARGET;
    if (layout == TextureLayout::UNORDERED_ACCESS) return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    if (layout == TextureLayout::DEPTH_STENCIL_WRITE) return D3D12_RESOURCE_STATE_DEPTH_WRITE;
    if (layout == TextureLayout::DEPTH_STENCIL_READ) return D3D12_RESOURCE_STATE_DEPTH_READ;
    // Our layout enum doesn't distinguish pixel/non-pixel shader visibility —
    // combine both legacy bits, matching how a resource bound to either stage
    // is conventionally described.
    if (layout == TextureLayout::SHADER_RESOURCE)
        return D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    if (layout == TextureLayout::COPY_SOURCE) return D3D12_RESOURCE_STATE_COPY_SOURCE;
    if (layout == TextureLayout::COPY_DEST) return D3D12_RESOURCE_STATE_COPY_DEST;

    ASSERT(false);
    return D3D12_RESOURCE_STATE_COMMON;
}

D3D12_BARRIER_SYNC to_native(BarrierSync flags)
{
    D3D12_BARRIER_SYNC result = D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_NONE;
    if ((flags & BarrierSync::ALL_SHADING) == BarrierSync::ALL_SHADING) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_ALL_SHADING;
    if ((flags & BarrierSync::NON_PIXEL_SHADING) == BarrierSync::NON_PIXEL_SHADING) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_NON_PIXEL_SHADING;
    if ((flags & BarrierSync::DRAW) == BarrierSync::DRAW) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_DRAW;

    if (check(flags & BarrierSync::NONE)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_NONE;
    if (check(flags & BarrierSync::INDEX_INPUT)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_INDEX_INPUT;
    if (check(flags & BarrierSync::VERTEX_SHADING)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_VERTEX_SHADING;
    if (check(flags & BarrierSync::PIXEL_SHADING)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_PIXEL_SHADING;
    if (check(flags & BarrierSync::DEPTH_STENCIL)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_DEPTH_STENCIL;
    if (check(flags & BarrierSync::RENDER_TARGET)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_RENDER_TARGET;
    if (check(flags & BarrierSync::COMPUTE_SHADING)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_COMPUTE_SHADING;
    if (check(flags & BarrierSync::RAYTRACING)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_RAYTRACING;
    if (check(flags & BarrierSync::COPY)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_COPY;
    if (check(flags & BarrierSync::RESOLVE)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_RESOLVE;
    if (check(flags & BarrierSync::EXECUTE_INDIRECT)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_EXECUTE_INDIRECT;
    if (check(flags & BarrierSync::PREDICATION)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_PREDICATION;
    if (check(flags & BarrierSync::EMIT_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_EMIT_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO;
    if (check(flags & BarrierSync::CLEAR_UNORDERED_ACCESS_VIEW)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_CLEAR_UNORDERED_ACCESS_VIEW;
    if (check(flags & BarrierSync::VIDEO_DECODE)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_VIDEO_DECODE;
    if (check(flags & BarrierSync::VIDEO_PROCESS)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_VIDEO_PROCESS;
    if (check(flags & BarrierSync::VIDEO_ENCODE)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_VIDEO_ENCODE;
    if (check(flags & BarrierSync::BUILD_RAYTRACING_ACCELERATION_STRUCTURE)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_BUILD_RAYTRACING_ACCELERATION_STRUCTURE;
    if (check(flags & BarrierSync::COPY_RAYTRACING_ACCELERATION_STRUCTURE)) result |= D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_COPY_RAYTRACING_ACCELERATION_STRUCTURE;

    if (check(flags & BarrierSync::SPLIT))
    {
        ASSERT(flags == BarrierSync::SPLIT);
        result = D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_SPLIT;
    }

    // ALL DOMINATES rather than having to stand alone.
    //
    // It means "synchronize against everything", so it subsumes any specific
    // stage OR-ed in with it -- ALL|COMPUTE_SHADING is just ALL. Requiring it
    // to appear by itself was an assert waiting to fire: merge_state combines
    // two compatible reads with `source | need`, so a resource whose resting
    // state (sync ALL) merges with a real use (sync COMPUTE_SHADING) produces
    // exactly that combination, and it is correct.
    if (check(flags & BarrierSync::ALL))
        result = D3D12_BARRIER_SYNC::D3D12_BARRIER_SYNC_ALL;

    return result;
}

D3D12_BARRIER_ACCESS to_native(BarrierAccess flags)
{
    D3D12_BARRIER_ACCESS result = D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_COMMON;

    if (check(flags & BarrierAccess::COMMON)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_COMMON;
    if (check(flags & BarrierAccess::VERTEX_BUFFER)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_VERTEX_BUFFER;
    if (check(flags & BarrierAccess::CONSTANT_BUFFER)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_CONSTANT_BUFFER;
    if (check(flags & BarrierAccess::INDEX_BUFFER)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_INDEX_BUFFER;
    if (check(flags & BarrierAccess::RENDER_TARGET)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_RENDER_TARGET;
    if (check(flags & BarrierAccess::UNORDERED_ACCESS)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_UNORDERED_ACCESS;
    if (check(flags & BarrierAccess::DEPTH_STENCIL_WRITE)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE;
    if (check(flags & BarrierAccess::DEPTH_STENCIL_READ)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ;
    if (check(flags & BarrierAccess::SHADER_RESOURCE)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_SHADER_RESOURCE;
    if (check(flags & BarrierAccess::STREAM_OUTPUT)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_STREAM_OUTPUT;
    if (check(flags & BarrierAccess::INDIRECT_ARGUMENT)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_INDIRECT_ARGUMENT;
    if (check(flags & BarrierAccess::PREDICATION)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_PREDICATION;
    if (check(flags & BarrierAccess::COPY_DEST)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_COPY_DEST;
    if (check(flags & BarrierAccess::COPY_SOURCE)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_COPY_SOURCE;
    if (check(flags & BarrierAccess::RESOLVE_DEST)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_RESOLVE_DEST;
    if (check(flags & BarrierAccess::RESOLVE_SOURCE)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_RESOLVE_SOURCE;
    if (check(flags & BarrierAccess::RAYTRACING_ACCELERATION_STRUCTURE_READ)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_RAYTRACING_ACCELERATION_STRUCTURE_READ;
    if (check(flags & BarrierAccess::RAYTRACING_ACCELERATION_STRUCTURE_WRITE)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_RAYTRACING_ACCELERATION_STRUCTURE_WRITE;
    if (check(flags & BarrierAccess::VIDEO_DECODE_READ)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_VIDEO_DECODE_READ;
    if (check(flags & BarrierAccess::VIDEO_DECODE_WRITE)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_VIDEO_DECODE_WRITE;
    if (check(flags & BarrierAccess::VIDEO_PROCESS_READ)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_VIDEO_PROCESS_READ;
    if (check(flags & BarrierAccess::VIDEO_PROCESS_WRITE)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_VIDEO_PROCESS_WRITE;
    if (check(flags & BarrierAccess::NO_ACCESS)) result |= D3D12_BARRIER_ACCESS::D3D12_BARRIER_ACCESS_NO_ACCESS;

    return result;
}

D3D12_RESOURCE_FLAGS to_native(const ResFlags& flags)
{
    D3D12_RESOURCE_FLAGS result = D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_NONE;

    if (check(flags & ResFlags::UnorderedAccess))
        result |= D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (check(flags & ResFlags::RenderTarget))
        result |= D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (check(flags & ResFlags::DepthStencil))
    {
        result |= D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        if (!check(flags & ResFlags::ShaderResource))
            result |= D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
    }
    if (check(flags & ResFlags::Raytracing))
        result |= D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_RAYTRACING_ACCELERATION_STRUCTURE | D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

    return result;
}

ResFlags from_native(D3D12_RESOURCE_FLAGS flags)
{
    ResFlags result = ResFlags::None;

    if (!(flags & D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        result |= ResFlags::ShaderResource;
    if (flags & D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)
        result |= ResFlags::UnorderedAccess;
    if (flags & D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)
        result |= ResFlags::RenderTarget;
    if (flags & D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
        result |= ResFlags::DepthStencil;
    if (flags & D3D12_RESOURCE_FLAGS::D3D12_RESOURCE_FLAG_RAYTRACING_ACCELERATION_STRUCTURE)
        result |= ResFlags::Raytracing;

    return result;
}

D3D12_VIEWPORT to_native(Viewport v)
{
    return D3D12_VIEWPORT{ v.pos.x, v.pos.y, v.size.x, v.size.y, v.depths.x, v.depths.y };
}

D3D_PRIMITIVE_TOPOLOGY to_native(HAL::PrimitiveTopologyType topology, HAL::PrimitiveTopologyFeed feed_type, bool adjusted, uint controlpoints)
{
    switch (topology)
    {
    case HAL::PrimitiveTopologyType::POINT:
    {
        ASSERT(feed_type == HAL::PrimitiveTopologyFeed::LIST);
        ASSERT(!adjusted);
        ASSERT(controlpoints == 0);
        return D3D_PRIMITIVE_TOPOLOGY_POINTLIST;
    }
    case HAL::PrimitiveTopologyType::LINE:
    {
        ASSERT(controlpoints == 0);
        switch (feed_type)
        {
        case HAL::PrimitiveTopologyFeed::LIST:
            return adjusted ? D3D_PRIMITIVE_TOPOLOGY_LINELIST_ADJ : D3D_PRIMITIVE_TOPOLOGY_LINELIST;
        case HAL::PrimitiveTopologyFeed::STRIP:
            return adjusted ? D3D_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ : D3D_PRIMITIVE_TOPOLOGY_LINESTRIP;
        }
    }
    case HAL::PrimitiveTopologyType::TRIANGLE:
    {
        ASSERT(controlpoints == 0);
        switch (feed_type)
        {
        case HAL::PrimitiveTopologyFeed::LIST:
            return adjusted ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        case HAL::PrimitiveTopologyFeed::STRIP:
            return adjusted ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ : D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
        }
    }
    case HAL::PrimitiveTopologyType::PATCH:
    {
        ASSERT(controlpoints >= 1 && controlpoints <= 32);
        return D3D_PRIMITIVE_TOPOLOGY(uint(D3D_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST) - 1 + controlpoints);
    }
    }
    ASSERT(false);
    return D3D_PRIMITIVE_TOPOLOGY::D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
}

D3D12_HIT_GROUP_TYPE to_native(HitGroupType type)
{
    static constexpr D3D12_HIT_GROUP_TYPE natives[] =
    {
        D3D12_HIT_GROUP_TYPE_TRIANGLES,
        D3D12_HIT_GROUP_TYPE_PROCEDURAL_PRIMITIVE
    };

    return natives[static_cast<uint>(type)];
}

D3D12_RAYTRACING_GEOMETRY_TYPE to_native(GeometryType type)
{
    static constexpr D3D12_RAYTRACING_GEOMETRY_TYPE natives[] =
    {
        D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
        D3D12_RAYTRACING_GEOMETRY_TYPE_PROCEDURAL_PRIMITIVE_AABBS
    };

    return natives[static_cast<uint>(type)];
}

D3D12_RAYTRACING_GEOMETRY_FLAGS to_native(GeometryFlags flags)
{
    static constexpr D3D12_RAYTRACING_GEOMETRY_FLAGS natives[] =
    {
        D3D12_RAYTRACING_GEOMETRY_FLAG_NONE,
        D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE
    };

    return natives[static_cast<uint>(flags)];
}

RaytracingDescNative to_native(const RaytracingBuildDescBottomInputs& inputs)
{
    RaytracingDescNative result;
    auto add_geometry = [&](const GeometryDesc& i)
    {
        D3D12_RAYTRACING_GEOMETRY_DESC geom;
        geom.Flags = to_native(i.flags);
        geom.Type = to_native(i.type);
        geom.Triangles.IndexBuffer = ::to_native(i.index_buffer);
        geom.Triangles.IndexCount = i.index_count;
        geom.Triangles.IndexFormat = ::to_native(i.index_format);
        geom.Triangles.VertexBuffer.StartAddress = ::to_native(i.vertex_buffer);
        geom.Triangles.VertexBuffer.StrideInBytes = i.vertex_stride_in_bytes;
        geom.Triangles.VertexCount = i.vertex_count;
        geom.Triangles.VertexFormat = ::to_native(i.vertex_format);
        geom.Triangles.Transform3x4 = ::to_native(i.transform_3x4);
        result.descs.emplace_back(geom);
    };

    for (auto& e : inputs.geometry)
        add_geometry(e);

    result.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE::D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    result.Flags = ::to_native(inputs.flags);
    result.DescsLayout = D3D12_ELEMENTS_LAYOUT::D3D12_ELEMENTS_LAYOUT_ARRAY;
    result.NumDescs = static_cast<uint>(result.descs.size());
    result.pGeometryDescs = result.descs.data();

    return std::move(result);
}

static_assert(sizeof(HAL::InstanceDesc) == sizeof(D3D12_RAYTRACING_INSTANCE_DESC));

const D3D12_RAYTRACING_INSTANCE_DESC& to_native(const InstanceDesc& desc)
{
    return reinterpret_cast<const D3D12_RAYTRACING_INSTANCE_DESC&>(desc);
}

D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS to_native(const RaytracingBuildDescTopInputs& inputs)
{
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS result;
    result.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE::D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    result.Flags = ::to_native(inputs.flags);
    result.DescsLayout = D3D12_ELEMENTS_LAYOUT::D3D12_ELEMENTS_LAYOUT_ARRAY;
    result.NumDescs = inputs.num_descs;
    result.InstanceDescs = ::to_native(inputs.instances);

    return result;
}