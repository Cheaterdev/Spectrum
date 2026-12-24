export module HAL:QueryHeap;
import Core;
import :Types;
import :Sampler;
import :Utils;
import :Device;
import :PagedAllocators;
import :API.QueryHeap;

using namespace HAL;


export namespace HAL
{
	struct QueryHeapDesc
	{
		uint count;
		QueryType type;
	};

	class QueryHeap:public shared_object<QueryHeap>, public object_state<tracked_object_state>, public tracked_object, public API::QueryHeap
	{

		friend class GPUTimer;
		QueryHeapDesc desc;

	
	public:
		using ptr = std::shared_ptr<QueryHeap>;
		QueryHeap(Device& device, const QueryHeapDesc & desc);
		std::vector<uint64> read_back_data;


		std::shared_ptr<QueryHeap> get_tracked();
		size_t get_size();
	};

	struct QueryContext
	{
		using HeapPageType = HAL::QueryHeap;
		using HeapMemoryOptions = QueryType;

		static constexpr size_t page_alignment = 64;
	};



	using QueryHandle = Allocators::PagedAllocation<HAL::QueryHeap>;

	class QueryHeapFactory :public Allocators::PageCache<QueryContext, GlobalAllocationPolicy>
	{
		Device& device;
		virtual PtrType make_heap(QueryType type, size_t size) override;

	public:
		QueryHeapFactory(Device& device);

	};
	template<class AllocationPolicy>
	class QueryHeapPageManager :public Allocators::PagedAllocator<QueryContext, AllocationPolicy>
	{
		Device& device;
	public:
		QueryHeapPageManager(Device& _device) :Allocators::PagedAllocator<QueryContext, AllocationPolicy>(_device.get_query_heap_factory()), device(_device) {}


	};

}

