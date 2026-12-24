module;
// Included here, not a header unit like the other wrappers: importers get the DirectXTex namespace below instead of
// the library's own DirectX one, which holds all of DirectXMath too.
#include <windows.h>
#include <directx/d3d12.h>
#include <directx/dxgiformat.h>
#include <DirectXTex.h>
#include <wincodec.h>
export module directxtex;

export namespace DirectXTex
{
    using TexMetadata        = ::DirectX::TexMetadata;
    using ScratchImage       = ::DirectX::ScratchImage;
    using Image              = ::DirectX::Image;
    using Blob               = ::DirectX::Blob;
    using WIC_FLAGS          = ::DirectX::WIC_FLAGS;
    using DDS_FLAGS          = ::DirectX::DDS_FLAGS;
    using TEX_COMPRESS_FLAGS = ::DirectX::TEX_COMPRESS_FLAGS;
    using TEX_FILTER_FLAGS   = ::DirectX::TEX_FILTER_FLAGS;
    using TEX_DIMENSION      = ::DirectX::TEX_DIMENSION;

    // Unscoped enum values promoted into this namespace for convenience
    inline constexpr WIC_FLAGS WIC_FLAGS_NONE = ::DirectX::WIC_FLAGS_NONE;
    
    // -------------------------------------------------------------------------
    // Free functions — thin inline wrappers forwarding to DirectX::
    // -------------------------------------------------------------------------
    inline HRESULT GetMetadataFromTGAFile(const wchar_t* szFile, DirectX::TexMetadata& metadata) noexcept { return DirectX::GetMetadataFromTGAFile(szFile, metadata); }
    inline HRESULT GetMetadataFromWICFile(const wchar_t* szFile, DirectX::WIC_FLAGS flags, DirectX::TexMetadata& metadata) noexcept { return DirectX::GetMetadataFromWICFile(szFile, flags, metadata); }
    inline HRESULT LoadFromTGAMemory(const void* pSource, size_t size, DirectX::TexMetadata* metadata, DirectX::ScratchImage& image) noexcept { return DirectX::LoadFromTGAMemory(static_cast<const uint8_t*>(pSource), size, metadata, image); }
    inline HRESULT LoadFromDDSMemory(const void* pSource, size_t size, DirectX::DDS_FLAGS flags, DirectX::TexMetadata* metadata, DirectX::ScratchImage& image) noexcept { return DirectX::LoadFromDDSMemory(static_cast<const uint8_t*>(pSource), size, flags, metadata, image); }
    inline HRESULT LoadFromWICMemory(const void* pSource, size_t size, DirectX::WIC_FLAGS flags, DirectX::TexMetadata* metadata, DirectX::ScratchImage& image) noexcept { return DirectX::LoadFromWICMemory(static_cast<const uint8_t*>(pSource), size, flags, metadata, image); }
    inline HRESULT GenerateMipMaps(const DirectX::Image* srcImages, size_t nimages, const DirectX::TexMetadata& metadata, DirectX::TEX_FILTER_FLAGS filter, size_t levels, DirectX::ScratchImage& mipChain) noexcept { return DirectX::GenerateMipMaps(srcImages, nimages, metadata, filter, levels, mipChain); }
    inline HRESULT SaveToWICMemory(const DirectX::Image& image, DirectX::WIC_FLAGS flags, const GUID& guidContainerFormat, DirectX::Blob& blob) noexcept { return DirectX::SaveToWICMemory(image, flags, guidContainerFormat, blob); }
}


export DEFINE_GUID(GUID_ContainerFormatPng,  0x1b7cfaf4, 0x713f, 0x473c, 0xbb, 0xcd, 0x61, 0x37, 0x42, 0x5f, 0xae, 0xaf);
