module HAL:PagedAllocators;

import Core;
import :Types;
import :Heap;
import :HeapAllocators;
import :DescriptorHeap;
import :QueryHeap;

template<class T>
concept IsCollectable = requires
{
	T::garbage_count;
};

namespace Allocators
{
	template<class Context, class AllocationPolicy>
	PageCache<Context, AllocationPolicy>::PageCache() = default;

	template<class Context, class AllocationPolicy>
	PageCache<Context, AllocationPolicy>::~PageCache() = default;

	template<class Context, class AllocationPolicy>
	void PageCache<Context, AllocationPolicy>::garbage_collect()
	{
		if constexpr (IsCollectable<Context>)
		{
			typename AllocationPolicy::LockPolicy::guard g(m);

			for (auto& list : all_heaps)
			{
				for (auto holder = list.second.begin(); holder != list.second.end();)
				{
					if (holder->allocator.is_empty())
						holder->free_counter++;
					else
						holder->free_counter = 0;

					if (holder->free_counter >= Context::garbage_count)
						holder = list.second.erase(holder); // reseat iterator to a valid value post-erase
					else
						++holder;
				}
			}
		}
	}

	template<class Context, class AllocationPolicy>
	auto PageCache<Context, AllocationPolicy>::allocate_page(Context::HeapMemoryOptions index, size_t size, PageOwnerInterface<typename Context::HeapPageType>& owner) -> PageType
	{
		typename AllocationPolicy::LockPolicy::guard g(m);

		auto& list = all_heaps[index];

		for (auto& holder : list)
		{
			auto handle = holder.allocator.try_allocate(size, Context::page_alignment);

			if (handle)
				return std::make_shared<AllocatorPage<typename Context::HeapPageType>>(holder.heap, owner, *handle);
		}

		auto heap = make_heap(index, size);
		list.emplace_back(heap, heap->get_size());

		auto& holder = list.back();

		auto handle = holder.allocator.allocate(size, Context::page_alignment);
		return std::make_shared<AllocatorPage<typename Context::HeapPageType>>(holder.heap, owner, handle);
	}

	template<class Context, class AllocationPolicy>
	void PageCache<Context, AllocationPolicy>::free(Context::HeapMemoryOptions index, PageType page)
	{
		typename AllocationPolicy::LockPolicy::guard g(m);
		page->inner_heap_page_handle.free_and_clear();
		//	free_heaps[index].push_back(page);
	}

	template class PageCache<HAL::ResourceContext, HAL::GlobalAllocationPolicy>;
	template class PageCache<HAL::DescriptorHeapContext, HAL::GlobalAllocationPolicy>;
	template class PageCache<HAL::QueryContext, HAL::GlobalAllocationPolicy>;
}
