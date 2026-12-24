export module HAL:API.DescriptorHeap;

import :API.Device;
import :Utils;
import :Types;
import :Descriptors;

import Core;

export namespace HAL
{
    namespace API
    {
        class DescriptorHeap;

        class Descriptor
        {
        protected:
            D3D12_CPU_DESCRIPTOR_HANDLE cpu_handle = {};
            D3D12_GPU_DESCRIPTOR_HANDLE gpu_handle = {};
        public:
            D3D12_CPU_DESCRIPTOR_HANDLE get_cpu() const { return cpu_handle; }
            D3D12_GPU_DESCRIPTOR_HANDLE get_gpu() const { return gpu_handle; }
        };
    }

    struct DescriptorHeapDesc
    {
        uint count;
        DescriptorHeapType heap_type;
        DescriptorHeapFlags flags;
    };

    class DescriptorHeap;
    class Descriptor;
    namespace API {

        class DescriptorHeap
        {
            friend class Descriptor;
        public:
            D3D::DescriptorHeap cpu_heap;
            D3D::DescriptorHeap gpu_heap;

            const DescriptorHeapDesc desc;
            const Device& device;

            CD3DX12_CPU_DESCRIPTOR_HANDLE cpu_start;
            CD3DX12_CPU_DESCRIPTOR_HANDLE gpu_cpu_start;
            CD3DX12_GPU_DESCRIPTOR_HANDLE gpu_start;

            uint handle_size;

            DescriptorHeap(Device& device, const DescriptorHeapDesc& desc);

            HAL::Descriptor operator[](uint i);

            // Batched CPU-heap -> GPU-heap sync. ranges are [from, to) absolute descriptor indices.
            void copy_ranges_to_gpu(std::span<const std::pair<uint64, uint64>> ranges);

            auto get_dx() const
            {
                if (gpu_heap)
                    return gpu_heap.Get();
                return cpu_heap.Get();
            }
        };
    }
}