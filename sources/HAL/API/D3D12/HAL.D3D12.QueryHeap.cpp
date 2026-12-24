module HAL:QueryHeap;

import :API.QueryHeap;
import d3d12;
import Core;
namespace HAL
{
    QueryHeap::QueryHeap(Device& device, const QueryHeapDesc& desc):desc(desc)
    {
        D3D12_QUERY_HEAP_DESC native_desc;
        native_desc.Count = desc.count;
        native_desc.NodeMask = 1;
        native_desc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        TEST(device, device.get_native_device()->CreateQueryHeap(&native_desc, IID_PPV_ARGS(&heap)));
        heap->SetName(L"QueryHeap");

        read_back_data.resize(desc.count);
    }

    namespace API
    {
        ComPtr<ID3D12QueryHeap> QueryHeap::get_native() const
        {
            return heap;
        }

    }
}