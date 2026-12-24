module HAL:HeapAllocators;
import Core;
import :Types;

namespace HAL
{

	HeapFactory::PtrType HeapFactory::make_heap(HeapIndex index, size_t size)
	{
		HeapDesc desc = { size, index.type, index.memory, HeapFlags::NONE };
		return std::make_shared<HAL::Heap>(device, desc);
	}

	void HeapFactory::_add(HeapIndex index, size_t n) noexcept
	{
		if (index.type == HeapType::UPLOAD)        _upload_bytes   += n;
		else if (index.type == HeapType::READBACK) _readback_bytes += n;
	}

	void HeapFactory::_sub(HeapIndex index, size_t n) noexcept
	{
		if (index.type == HeapType::UPLOAD)        _upload_bytes   -= n;
		else if (index.type == HeapType::READBACK) _readback_bytes -= n;
	}

	HeapFactory::PageType HeapFactory::allocate_page(HeapIndex index, size_t size, Allocators::PageOwnerInterface<HAL::Heap>& owner)
	{
		auto page = Base::allocate_page(index, size, owner);
		_add(index, page->inner_heap_page_handle.get_size());
		return page;
	}

	void HeapFactory::free(HeapIndex index, PageType page)
	{
		_sub(index, page->inner_heap_page_handle.get_size());
		Base::free(index, page);
	}

	HeapFactory::HeapFactory(Device& device) : device(device) {}

}
