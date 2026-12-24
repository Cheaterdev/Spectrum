module HAL:Format;

import :Format;

import d3d12;
import dxgi;
import Core;

namespace HAL
{
    bool Format::is_shader_visible() const
    {
        switch (native_format)
        {

        case D32_FLOAT_S8X24_UINT:
        case R32_FLOAT_X8X24_TYPELESS:
        case X32_TYPELESS_G8X24_UINT:
        case D24_UNORM_S8_UINT:
        case R24_UNORM_X8_TYPELESS:
        case X24_TYPELESS_G8_UINT:
            return false;
        default:
            return true;
        }
    }

    bool Format::is_compressed() const
    {
        switch (native_format)
        {
        case DXGI_FORMAT_BC1_TYPELESS:
        case DXGI_FORMAT_BC1_UNORM:
        case DXGI_FORMAT_BC1_UNORM_SRGB:
        case DXGI_FORMAT_BC2_TYPELESS:
        case DXGI_FORMAT_BC2_UNORM:
        case DXGI_FORMAT_BC2_UNORM_SRGB:
        case DXGI_FORMAT_BC3_TYPELESS:
        case DXGI_FORMAT_BC3_UNORM:
        case DXGI_FORMAT_BC3_UNORM_SRGB:
        case DXGI_FORMAT_BC4_TYPELESS:
        case DXGI_FORMAT_BC4_UNORM:
        case DXGI_FORMAT_BC4_SNORM:
        case DXGI_FORMAT_BC5_TYPELESS:
        case DXGI_FORMAT_BC5_UNORM:
        case DXGI_FORMAT_BC5_SNORM:
        case DXGI_FORMAT_BC6H_TYPELESS:
        case DXGI_FORMAT_BC6H_UF16:
        case DXGI_FORMAT_BC6H_SF16:
        case DXGI_FORMAT_BC7_TYPELESS:
        case DXGI_FORMAT_BC7_UNORM:
        case DXGI_FORMAT_BC7_UNORM_SRGB:
            return true;
        default:
            return false;
        }
    }

    bool Format::is_srgb() const
    {
        switch (native_format)
        {
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_BC1_UNORM_SRGB:
        case DXGI_FORMAT_BC2_UNORM_SRGB:
        case DXGI_FORMAT_BC3_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        case DXGI_FORMAT_BC7_UNORM_SRGB:
            return true;

        default:
            return false;
        }
    }

    bool Format::is_blendable() const
    {
        switch (native_format)
        {
        case R32G32B32A32_FLOAT:
        case R32G32B32_FLOAT:
        case R16G16B16A16_FLOAT:
        case R16G16B16A16_UNORM:
        case R16G16B16A16_SNORM:
        case R32G32_FLOAT:
        case R10G10B10A2_UNORM:
        case R11G11B10_FLOAT:
        case R8G8B8A8_UNORM:
        case R8G8B8A8_UNORM_SRGB:
        case R8G8B8A8_SNORM:
        case R16G16_FLOAT:
        case R16G16_UNORM:
        case R16G16_SNORM:
        case R32_FLOAT:
        case R8G8_UNORM:
        case R8G8_SNORM:
        case R16_FLOAT:
        case R16_UNORM:
        case R16_SNORM:
        case R8_UNORM:
        case R8_SNORM:
        case A8_UNORM:
        case R8G8_B8G8_UNORM:
        case G8R8_G8B8_UNORM:
        case B5G6R5_UNORM:
        case B5G5R5A1_UNORM:
        case B8G8R8A8_UNORM:
        case B8G8R8X8_UNORM:
        case B8G8R8A8_UNORM_SRGB:
        case B8G8R8X8_UNORM_SRGB:
            return true;

        default:
            return false;
        }
    }
    Format  Format::to_dsv() const
    {
        switch (native_format)
        {
        case R32_TYPELESS:
            return D32_FLOAT;

        case R16_TYPELESS:
            return D16_UNORM;

        case R8_TYPELESS:
            return R8_TYPELESS; //oops!

        default:
            return *this;
        }
    }

    Format Format::to_typeless() const
    {

        switch (native_format)
        {
        case R8G8B8A8_UNORM_SRGB:
        case R8G8B8A8_UNORM:
        case R8G8B8A8_UINT:
        case R8G8B8A8_SNORM:
        case R8G8B8A8_SINT:
            return HAL::Format::R8G8B8A8_TYPELESS;

        default:
            return *this;
        }
    }

    Format Format::to_srv() const
    {

        switch (native_format)
        {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
            return HAL::Format::R8G8B8A8_UNORM;

        case DXGI_FORMAT_R32_TYPELESS:
            return HAL::Format::R32_FLOAT;

        case DXGI_FORMAT_R16_TYPELESS:
            return HAL::Format::R16_FLOAT;

        case DXGI_FORMAT_R8_TYPELESS:
            return HAL::Format::R8_UNORM;

        default:
            return *this;
        }
    }

    Format Format::to_srgb() const
    {
        switch (native_format)
        {
        // Concrete UNORM inputs.
        case DXGI_FORMAT_R8G8B8A8_UNORM:    return HAL::Format::R8G8B8A8_UNORM_SRGB;
        case DXGI_FORMAT_B8G8R8A8_UNORM:    return HAL::Format::B8G8R8A8_UNORM_SRGB;
        case DXGI_FORMAT_B8G8R8X8_UNORM:    return HAL::Format::B8G8R8X8_UNORM_SRGB;
        case DXGI_FORMAT_BC1_UNORM:         return HAL::Format::BC1_UNORM_SRGB;
        case DXGI_FORMAT_BC2_UNORM:         return HAL::Format::BC2_UNORM_SRGB;
        case DXGI_FORMAT_BC3_UNORM:         return HAL::Format::BC3_UNORM_SRGB;
        case DXGI_FORMAT_BC7_UNORM:         return HAL::Format::BC7_UNORM_SRGB;

        // TYPELESS inputs -- loaded textures are commonly stored typeless
        // (see to_srv(), which resolves these to their plain UNORM sibling
        // the same way); resolve straight to the _SRGB concrete format here
        // rather than leaving TYPELESS to fall through to `default`, which
        // produced an invalid (TYPELESS) SRV format ("not a fully qualified
        // Format castable from the Format of the Resource").
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return HAL::Format::R8G8B8A8_UNORM_SRGB;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: return HAL::Format::B8G8R8A8_UNORM_SRGB;
        case DXGI_FORMAT_B8G8R8X8_TYPELESS: return HAL::Format::B8G8R8X8_UNORM_SRGB;
        case DXGI_FORMAT_BC1_TYPELESS:      return HAL::Format::BC1_UNORM_SRGB;
        case DXGI_FORMAT_BC2_TYPELESS:      return HAL::Format::BC2_UNORM_SRGB;
        case DXGI_FORMAT_BC3_TYPELESS:      return HAL::Format::BC3_UNORM_SRGB;
        case DXGI_FORMAT_BC7_TYPELESS:      return HAL::Format::BC7_UNORM_SRGB;

        default:
            return *this;
        }
    }

    uint Format::size()const
    {
        switch (native_format)
        {
        case DXGI_FORMAT_R32G32B32A32_TYPELESS:
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
        case DXGI_FORMAT_R32G32B32A32_UINT:
        case DXGI_FORMAT_R32G32B32A32_SINT:
            return 128;

        case DXGI_FORMAT_R32G32B32_TYPELESS:
        case DXGI_FORMAT_R32G32B32_FLOAT:
        case DXGI_FORMAT_R32G32B32_UINT:
        case DXGI_FORMAT_R32G32B32_SINT:
            return 96;

        case DXGI_FORMAT_R16G16B16A16_TYPELESS:
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_UNORM:
        case DXGI_FORMAT_R16G16B16A16_UINT:
        case DXGI_FORMAT_R16G16B16A16_SNORM:
        case DXGI_FORMAT_R16G16B16A16_SINT:
        case DXGI_FORMAT_R32G32_TYPELESS:
        case DXGI_FORMAT_R32G32_FLOAT:
        case DXGI_FORMAT_R32G32_UINT:
        case DXGI_FORMAT_R32G32_SINT:
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
        case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
            return 64;

        case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R10G10B10A2_UINT:
        case DXGI_FORMAT_R11G11B10_FLOAT:
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_R8G8B8A8_UINT:
        case DXGI_FORMAT_R8G8B8A8_SNORM:
        case DXGI_FORMAT_R8G8B8A8_SINT:
        case DXGI_FORMAT_R16G16_TYPELESS:
        case DXGI_FORMAT_R16G16_FLOAT:
        case DXGI_FORMAT_R16G16_UNORM:
        case DXGI_FORMAT_R16G16_UINT:
        case DXGI_FORMAT_R16G16_SNORM:
        case DXGI_FORMAT_R16G16_SINT:
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
        case DXGI_FORMAT_R32_FLOAT:
        case DXGI_FORMAT_R32_UINT:
        case DXGI_FORMAT_R32_SINT:
        case DXGI_FORMAT_R24G8_TYPELESS:
        case DXGI_FORMAT_D24_UNORM_S8_UINT:
        case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
        case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        case DXGI_FORMAT_R9G9B9E5_SHAREDEXP:
        case DXGI_FORMAT_R8G8_B8G8_UNORM:
        case DXGI_FORMAT_G8R8_G8B8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8X8_UNORM:
        case DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM:
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_TYPELESS:
        case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
            return 32;

        case DXGI_FORMAT_R8G8_TYPELESS:
        case DXGI_FORMAT_R8G8_UNORM:
        case DXGI_FORMAT_R8G8_UINT:
        case DXGI_FORMAT_R8G8_SNORM:
        case DXGI_FORMAT_R8G8_SINT:
        case DXGI_FORMAT_R16_TYPELESS:
        case DXGI_FORMAT_R16_FLOAT:
        case DXGI_FORMAT_D16_UNORM:
        case DXGI_FORMAT_R16_UNORM:
        case DXGI_FORMAT_R16_UINT:
        case DXGI_FORMAT_R16_SNORM:
        case DXGI_FORMAT_R16_SINT:
        case DXGI_FORMAT_B5G6R5_UNORM:
        case DXGI_FORMAT_B5G5R5A1_UNORM:
            return 16;

        case DXGI_FORMAT_R8_TYPELESS:
        case DXGI_FORMAT_R8_UNORM:
        case DXGI_FORMAT_R8_UINT:
        case DXGI_FORMAT_R8_SNORM:
        case DXGI_FORMAT_R8_SINT:
        case DXGI_FORMAT_A8_UNORM:
            return 8;

        case DXGI_FORMAT_R1_UNORM:
            return 1;

        case DXGI_FORMAT_BC1_TYPELESS:
        case DXGI_FORMAT_BC1_UNORM:
        case DXGI_FORMAT_BC1_UNORM_SRGB:
            return 4;

        case DXGI_FORMAT_BC2_TYPELESS:
        case DXGI_FORMAT_BC2_UNORM:
        case DXGI_FORMAT_BC2_UNORM_SRGB:
        case DXGI_FORMAT_BC3_TYPELESS:
        case DXGI_FORMAT_BC3_UNORM:
        case DXGI_FORMAT_BC3_UNORM_SRGB:
        case DXGI_FORMAT_BC4_TYPELESS:
        case DXGI_FORMAT_BC4_UNORM:
        case DXGI_FORMAT_BC4_SNORM:
        case DXGI_FORMAT_BC5_TYPELESS:
        case DXGI_FORMAT_BC5_UNORM:
        case DXGI_FORMAT_BC5_SNORM:
        case DXGI_FORMAT_BC6H_TYPELESS:
        case DXGI_FORMAT_BC6H_UF16:
        case DXGI_FORMAT_BC6H_SF16:
        case DXGI_FORMAT_BC7_TYPELESS:
        case DXGI_FORMAT_BC7_UNORM:
        case DXGI_FORMAT_BC7_UNORM_SRGB:
            return 8;

        default:
            ASSERT(false); // unhandled format
            std::unreachable();
        }
    }

    uint Format::get_default_mapping() const
    {
        return D3D12::DEFAULT_SHADER_4_COMPONENT_MAPPING;

        switch (native_format)
        {
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_R32_FLOAT:
        case DXGI_FORMAT_R16_TYPELESS:
        case DXGI_FORMAT_R16_FLOAT:
            return D3D12::SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0;

        default:
            return D3D12::DEFAULT_SHADER_4_COMPONENT_MAPPING;
        }
    }

    SurfaceInfo  Format::surface_info(uint2 size) const
    {
        uint64 num_bytes = 0;
        uint row_bytes = 0;
        uint num_rows = 0;

        bool bc = false;
        bool packed = false;
        uint bytes_per_block = 0;

        switch (native_format)
        {
        case DXGI_FORMAT_BC1_TYPELESS:
        case DXGI_FORMAT_BC1_UNORM:
        case DXGI_FORMAT_BC1_UNORM_SRGB:
        case DXGI_FORMAT_BC4_TYPELESS:
        case DXGI_FORMAT_BC4_UNORM:
        case DXGI_FORMAT_BC4_SNORM:
            bc = true;
            bytes_per_block = 8;
            break;

        case DXGI_FORMAT_BC2_TYPELESS:
        case DXGI_FORMAT_BC2_UNORM:
        case DXGI_FORMAT_BC2_UNORM_SRGB:
        case DXGI_FORMAT_BC3_TYPELESS:
        case DXGI_FORMAT_BC3_UNORM:
        case DXGI_FORMAT_BC3_UNORM_SRGB:
        case DXGI_FORMAT_BC5_TYPELESS:
        case DXGI_FORMAT_BC5_UNORM:
        case DXGI_FORMAT_BC5_SNORM:
        case DXGI_FORMAT_BC6H_TYPELESS:
        case DXGI_FORMAT_BC6H_UF16:
        case DXGI_FORMAT_BC6H_SF16:
        case DXGI_FORMAT_BC7_TYPELESS:
        case DXGI_FORMAT_BC7_UNORM:
        case DXGI_FORMAT_BC7_UNORM_SRGB:
            bc = true;
            bytes_per_block = 16;
            break;

        case DXGI_FORMAT_R8G8_B8G8_UNORM:
        case DXGI_FORMAT_G8R8_G8B8_UNORM:
            packed = true;
            break;
        }

        if (bc)
        {
            uint num_blocks_wide = 0;

            if (size.x > 0)
                num_blocks_wide = std::max<uint>(1, (size.x + 3) / 4);

            uint num_blocks_high = 0;

            if (size.y > 0)
                num_blocks_high = std::max<uint>(1, (size.y + 3) / 4);

            row_bytes = num_blocks_wide * bytes_per_block;
            num_rows = num_blocks_high;
        }

        else if (packed)
        {
            row_bytes = ((size.x + 1) >> 1) * 4;
            num_rows = size.y;
        }

        else
        {
            uint bpp = this->size();
            row_bytes = (size.x * bpp + 7) / 8; // round up to nearest byte
            num_rows = size.y;
        }

        num_bytes = row_bytes * num_rows;
        return { num_bytes,row_bytes,num_rows };
    }

}
