module HAL:Heap;

import :API.CommandList;
import :Resource.Buffer;

import d3d12;
import Core;

namespace HAL
{
    Heap::Heap(Device& device, const HeapDesc& desc):desc(desc)
    {
        D3D12_HEAP_DESC native_desc;
        native_desc.Alignment = D3D12::DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
        native_desc.Flags = ::to_native(desc.flags);
        native_desc.SizeInBytes = desc.size;
        native_desc.Properties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        native_desc.Properties.CreationNodeMask = 0;
        native_desc.Properties.VisibleNodeMask = 0;
        native_desc.Properties.Type = ::to_native(desc.type);
        native_desc.Properties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;

        if(native_desc.Properties.Type==D3D12_HEAP_TYPE::D3D12_HEAP_TYPE_UPLOAD&&device.get_properties().direct_gpu_upload_heap )
        {
            native_desc.Properties.Type=D3D12_HEAP_TYPE::D3D12_HEAP_TYPE_GPU_UPLOAD ;
        }
        device.native_device->CreateHeap(&native_desc, IID_PPV_ARGS(&native_heap));

        if constexpr (Debug::check_errors)    TEST(device, device.native_device->GetDeviceRemovedReason());

        if (desc.flags != HeapFlags::TEXTURES_ONLY && desc.flags != HeapFlags::RTDS_ONLY)
        {
            CD3DX12_RESOURCE_DESC resource_desc = CD3DX12_RESOURCE_DESC::Buffer(desc.size);

            D3D12_RESOURCE_STATES state = desc.type == HeapType::UPLOAD ? D3D12_RESOURCE_STATES::D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATES::D3D12_RESOURCE_STATE_COPY_DEST;
            device.native_device->CreatePlacedResource(
                native_heap.Get(),
                0,
                &resource_desc,
                state,
                nullptr,
                IID_PPV_ARGS(&cpu_buffer));

            gpu_address = (GPUAddressPtr)cpu_buffer->GetGPUVirtualAddress();

            if (desc.type != HeapType::DEFAULT)
            {
                D3D12_RANGE range;
                range.Begin = 0;
                range.End = desc.size;

                cpu_buffer->Map(0, &range, reinterpret_cast<void**>(&cpu_address));

            }
        }

        buffer.reset(new HAL::Buffer(device, ResourceDesc::buffer(desc.size), PlacementAddress { this,0 }));

        if(native_desc.Properties.Type==D3D12_HEAP_TYPE::D3D12_HEAP_TYPE_UPLOAD )
        {
            buffer->set_name("Upload Heap Buffer");
        }else if(native_desc.Properties.Type==D3D12_HEAP_TYPE::D3D12_HEAP_TYPE_READBACK)
        {
            buffer->set_name("Readback Heap Buffer");
        }else
        {
            buffer->set_name("GPU Heap Buffer");
        }

    }

    std::span<std::byte> Heap::get_data()
    {
        return std::span(cpu_address, cpu_address ? desc.size : 0);
    }

    namespace API
    {
        Heap::~Heap()
        {
            if (cpu_address) cpu_buffer->Unmap(0, nullptr);
        }

        GPUAddressPtr Heap::get_address() const
        {
            return gpu_address;
        }
    }
}