module HAL:PagedAllocators;

import Core;
import :Types;
import :Heap;
import :HeapAllocators;
import :DescriptorHeap;
import :QueryHeap;

template<class T>
concept isCollectable = requires
{
	T::GarbageCount;
};

namespace Allocators
{
	template<class Context, class AllocationPolicy>
	PageCache<Context, AllocationPolicy>::PageCache() = default;

	template<class Context, class AllocationPolicy>
	PageCache<Context, AllocationPolicy>::~PageCache() = default;

	template<class Context, class AllocationPolicy>
	void PageCache<Context, AllocationPolicy>::GarbageCollect()
	{
		if constexpr (isCollectable<Context>)
		{
			typename AllocationPolicy::LockPolicy::guard g(m);

			for (auto& list : all_heaps)
			{
				for (auto holder = list.second.begin(); holder != list.second.end();)
				{
					if (holder->allocator.isEmpty())
						holder->free_counter++;
					else
						holder->free_counter = 0;

					if (holder->free_counter >= Context::GarbageCount)
						holder = list.second.erase(holder); // reseat iterator to a valid value post-erase
					else
						++holder;
				}
			}
		}
	}

	template<class Context, class AllocationPolicy>
	auto PageCache<Context, AllocationPolicy>::AllocatePage(Context::HeapMemoryOptions index, size_t size, PageOwnerInterface<typename Context::HeapPageType>& owner) -> page_type
	{
		typename AllocationPolicy::LockPolicy::guard g(m);

		auto& list = all_heaps[index];

		for (auto& holder : list)
		{
			auto handle = holder.allocator.TryAllocate(size, Context::PageAlignment);

			if (handle)
				return std::make_shared<AllocatorPage<typename Context::HeapPageType>>(holder.heap, owner, *handle);
		}

		auto heap = make_heap(index, size);
		list.emplace_back(heap, heap->get_size());

		auto& holder = list.back();

		auto handle = holder.allocator.Allocate(size, Context::PageAlignment);
		return std::make_shared<AllocatorPage<typename Context::HeapPageType>>(holder.heap, owner, handle);
	}

	template<class Context, class AllocationPolicy>
	void PageCache<Context, AllocationPolicy>::Free(Context::HeapMemoryOptions index, page_type page)
	{
		typename AllocationPolicy::LockPolicy::guard g(m);
		page->inner_heap_page_handle.FreeAndClear();
		//	free_heaps[index].push_back(page);
	}

	template class PageCache<HAL::ResourceContext, HAL::GlobalAllocationPolicy>;
	template class PageCache<HAL::DescriptorHeapContext, HAL::GlobalAllocationPolicy>;
	template class PageCache<HAL::QueryContext, HAL::GlobalAllocationPolicy>;
}
