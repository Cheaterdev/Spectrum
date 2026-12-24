export module HAL:PagedAllocators;

import Core;

export namespace Allocators
{

	template<class Context, class LockPolicy>
	class PagePool;

	template<class HeapPageType>
	struct AllocatorPage;


	template<class HeapPageType>
	struct PagedAllocation
	{


		PagedAllocation() = default;
		PagedAllocation(const allocator_handle& handle, std::shared_ptr<AllocatorPage<HeapPageType>> page) :handle(handle), page(page)
		{
			offset = handle.get_offset();
			size = handle.get_size();
		}

		std::shared_ptr<HeapPageType> get_heap() const
		{
			auto p = page.lock();
			if (p) return p->get_heap();

			return nullptr;
		}

		operator bool()const
		{
			return !!handle.get_owner();
		}
		inline uint64 get_offset() const { return offset; }
		inline uint64 get_size() const { return size; }

		void free();

		bool can_free() const;
		bool operator<(const PagedAllocation& other)const
		{
			if (get_heap() != other.get_heap()) return get_heap() < other.get_heap();

			return get_offset() < other.get_offset();
		}

		bool operator!=(const PagedAllocation& other)const
		{
			if (get_heap() != other.get_heap()) return true;

			return get_offset() != other.get_offset();
		}

		bool operator==(const PagedAllocation& other)const
		{
			if (get_heap() != other.get_heap()) return false;

			return get_offset() == other.get_offset();
		}
		//private:

		allocator_handle handle;
		std::weak_ptr<AllocatorPage<HeapPageType>>page;
		uint64 offset = 0;
		uint64 size = 0;
	};

	template<class HeapPageType>
	class PageOwnerInterface
	{
	public:
		virtual PagedAllocation<HeapPageType> alloc(size_t size, size_t alignment, const alloc_sync_tag* constraint = nullptr) = 0;
		virtual void free(PagedAllocation<HeapPageType>& handle) = 0;

		virtual bool can_free() = 0;
	};
	template<class Context>
	class PageSourceInterface
	{
	public:
		using PtrType = std::shared_ptr<typename Context::HeapPageType>;
		using PageType = std::shared_ptr < AllocatorPage<typename Context::HeapPageType>>;
		virtual PageType allocate_page(Context::HeapMemoryOptions index, size_t size, PageOwnerInterface<typename Context::HeapPageType>& owner) = 0;
		virtual void free(Context::HeapMemoryOptions index, PageType page) = 0;
	};

	template<class HeapPageType>
	struct AllocatorPage
	{
		using ptr = std::shared_ptr<AllocatorPage>;
		using HandleType = PagedAllocation<HeapPageType>;
		std::shared_ptr<HeapPageType> heap;
		PageOwnerInterface<HeapPageType>& owner;

		std::unique_ptr<::allocator> allocator;
		allocator_handle inner_heap_page_handle;
		uint64 offset = 0;

		AllocatorPage(std::shared_ptr<HeapPageType> heap, PageOwnerInterface<HeapPageType>& owner, allocator_handle handle) : owner(owner), heap(heap), inner_heap_page_handle(handle)
		{

			//	ASSERT(allocator->get_size()==handle.get_size());
			offset = inner_heap_page_handle.get_offset();
		}
		virtual ~AllocatorPage() = default;
		void handle_free(HandleType& handle)
		{
			owner.free(handle);
		}

		std::shared_ptr<HeapPageType> get_heap()
		{
			return heap;
		}

		size_t get_size()
		{
			return allocator->get_size();
		}

		uint64 get_offset() const
		{
			return offset;
		}

		bool can_free() const
		{
			return owner.can_free();
		}
	};
	// Defined and instantiated for every context in HAL.PagedAllocators.cpp: with the bodies here, every file that
	// imports HAL compiled them again.
	template<class Context, class AllocationPolicy>
	class PageCache : public PageSourceInterface<Context>
	{
	protected:
		using typename PageSourceInterface<Context>::PtrType;
		using typename PageSourceInterface<Context>::PageType;

		struct PageAllocator
		{
			PtrType heap;
			block_allocator allocator;
			uint free_counter = 0;
			PageAllocator(PtrType heap, size_t size) :heap(heap), allocator(size) {}
		};

		using HeapList = std::list< PageAllocator>;
		std::map<typename Context::HeapMemoryOptions, HeapList> all_heaps;

		typename AllocationPolicy::LockPolicy::mutex m;

		virtual PtrType make_heap(Context::HeapMemoryOptions index, size_t size) = 0;
	public:
		PageCache();
		~PageCache();

		void garbage_collect();
		PageType allocate_page(Context::HeapMemoryOptions index, size_t size, PageOwnerInterface<typename Context::HeapPageType>& owner) override;
		void free(Context::HeapMemoryOptions index, PageType page) override;
	};


	template<class Context, class AllocationPolicy>
	class PagePool :public PageOwnerInterface<typename Context::HeapPageType>
	{
		const typename Context::HeapMemoryOptions creation_info;
		using PageList = std::set<typename  AllocatorPage<typename Context::HeapPageType>::ptr>;


		typename AllocationPolicy::LockPolicy::mutex m;
		PageList all_pages;

		bool del_heaps;



		PageSourceInterface<Context>& factory;
	public:
		PagePool(PageSourceInterface<Context>& factory, Context::HeapMemoryOptions index, bool del_heaps = true) :factory(factory), creation_info(index), del_heaps(del_heaps)
		{

		}


		PagedAllocation<typename Context::HeapPageType> alloc(size_t size, size_t alignment, const alloc_sync_tag* constraint = nullptr) override
		{
			typename AllocationPolicy::LockPolicy::guard g(m);


			for (auto& page : all_pages)
			{
				auto handle = page->allocator->try_allocate(size, alignment, constraint);

				if (handle)
				{

					ASSERT(handle->get_offset() + size <= page->get_offset() + page->get_size());
					return { *handle, page };
				}
			}
			auto pagesize = std::max(math::round_up(size, Context::page_alignment), Context::page_alignment);


			auto page = factory.allocate_page(creation_info, pagesize, *this);
			page->allocator.reset(new typename AllocationPolicy::AllocatorType(page->inner_heap_page_handle.get_offset(), page->inner_heap_page_handle.get_offset() + pagesize));
			all_pages.insert(page);
			auto handle = page->allocator->allocate(size, alignment);
			ASSERT(handle.get_offset() + size <= page->get_offset() + page->get_size());
			return { handle, page };

		}

		void free(PagedAllocation<typename Context::HeapPageType>& handle) override
		{
			typename AllocationPolicy::LockPolicy::guard g(m);

			auto page = handle.page.lock();
			handle.handle.free_and_clear();

			//uint t = heap.use_count();
			if (del_heaps && page->allocator->is_empty())
			{
				//				ASSERT(all_pages.count(page) == 1);
				all_pages.erase(page);
				factory.free(creation_info, page);
			}
		}

		bool can_free()override
		{
			return  !(std::is_same_v<typename AllocationPolicy::AllocatorType, linear_allocator>);
		}
		void for_each(std::function<void(const typename Context::HeapMemoryOptions& options, uint64, uint64, std::shared_ptr<typename Context::HeapPageType>)> f)
		{
			typename AllocationPolicy::LockPolicy::guard g(m);
			for (auto& heap : all_pages)
			{
				f(creation_info, heap->get_offset(), (uint64)heap->allocator->get_max_usage(), heap->heap);
			}
		}

		void reset()
		{
			typename AllocationPolicy::LockPolicy::guard g(m);
			for (auto& page : all_pages)
			{
				page->allocator->reset();
				factory.free(creation_info, page);
			}

			all_pages.clear();
		}
	};



	// for tiles now, only

	template<class Context, class AllocationPolicy>
	class PagedAllocator
	{
		using FlagsMap = std::map<typename Context::HeapMemoryOptions, std::shared_ptr<PagePool<Context, AllocationPolicy>>>;

		typename AllocationPolicy::LockPolicy::mutex m;
		FlagsMap creators;
		bool del_heaps;
		PageSourceInterface<Context>& factory;
	public:
		using HeapMemoryOptions = typename Context::HeapMemoryOptions;
		using HandleType = PagedAllocation<typename Context::HeapPageType>;
		PagedAllocator(PageSourceInterface<Context>& factory, bool del_heaps = true) :factory(factory), del_heaps(del_heaps)
		{

		}
		PagedAllocation<typename Context::HeapPageType> alloc(size_t size, size_t alignment, typename Context::HeapMemoryOptions options, const alloc_sync_tag* constraint = nullptr)
		{
			ASSERT(size > 0);
			typename AllocationPolicy::LockPolicy::guard g(m);
			auto& creator = creators[options];

			if (!creator)
			{
				creator = std::make_shared<PagePool<Context, AllocationPolicy>>(factory, options, del_heaps);
			}

			auto res = creator->alloc(size, alignment, constraint);
			ASSERT(res.get_offset() % alignment == 0);

			ASSERT(res.get_offset() + size <= res.get_heap()->get_size());
			return res;
		}

		void for_each(std::function<void(const typename Context::HeapMemoryOptions& options, uint64, uint64, std::shared_ptr<typename Context::HeapPageType>)>f)
		{
			typename AllocationPolicy::LockPolicy::guard g(m);
			for (auto& [opt, creator] : creators)
			{
				creator->for_each(f);
			}
		}

		void reset()
		{
			for (auto& [opt, creator] : creators)
			{
				creator->reset();
			}
		}
	};


	template<class HeapPageType>
	void PagedAllocation<HeapPageType>::free()
	{
		if (!handle) return;

		auto p = page.lock();
		if (p)
			p->handle_free(*this);
	}


	template<class HeapPageType>
	bool PagedAllocation<HeapPageType>::can_free() const
	{
		auto p = page.lock();
		if (p)
			return p->can_free();

		return false;
	}
}

