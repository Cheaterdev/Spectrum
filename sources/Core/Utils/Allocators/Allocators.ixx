export module Core:Allocators;

import :Debug;
import :Utils;
import stl.core;

export
{
	struct MemoryInfo
	{
		uint64 offset = 0;
		uint64 size = 0;
		uint64 reset_id = 0;

		MemoryInfo() = default;
		MemoryInfo(uint64 offset, uint64 size, uint64 reset_id) : offset(offset), size(size), reset_id(reset_id) {}

		bool operator==(const MemoryInfo&) const = default;
	};

	class Allocator;

	class AllocatorHandle
	{
	protected:
		MemoryInfo info;
		Allocator* owner = nullptr;
	public:
		AllocatorHandle() = default;
		AllocatorHandle(const MemoryInfo& info, Allocator* owner);

		uint64 get_offset() const;
		uint64 get_size() const;
		uint64 get_reset_id() const;
		const MemoryInfo& get_info() const { return info; }
		Allocator* get_owner() const;

		operator bool() const;
		bool operator==(const AllocatorHandle&) const = default;

		void Free();
		void FreeAndClear();
	};

	// Per-lane progress watermarks describing "who has finished with this memory".
	// Lane = an independently progressing timeline (for GPU use: one per command
	// queue); the value is that lane's progress counter. `epoch` is the batch the
	// tag was recorded in (for GPU use: the frame), and 0 means "never owned".
	struct AllocSyncTag
	{
		static constexpr size_t MaxLanes = 4;

		uint64                     epoch = 0;
		std::array<uint, MaxLanes> lane{};

		// Recorded in an epoch older than the requester's (or never owned at all), so
		// permanently safe for everyone from here on. Callers are expected to fully
		// order epochs against each other — for GPU use the frame boundary already
		// waits across queues.
		bool stale_for(const AllocSyncTag& requester) const;

		// May a requester holding `requester` take memory last owned under *this*?
		// Inside one epoch the requester must be at or past the owner on every lane.
		bool satisfied_by(const AllocSyncTag& requester) const;
	};

	class Allocator
	{
	public:
		THREAD_CHECKER

		virtual ~Allocator() = default;

		template<class T = std::byte>
		AllocatorHandle Allocate(uint64 size, uint64 align = sizeof(T))
		{
			auto res = TryAllocate(size * sizeof(T), align);

			if (res)
				return *res;

			ASSERT(false);

			return AllocatorHandle();
		}

		virtual std::optional<AllocatorHandle> TryAllocate(uint64 size, uint64 align = 1) = 0;
		virtual void Free(AllocatorHandle& handle) = 0;

		// Constraint-aware entry points. `constraint` describes what the requester is
		// ordered after, and `tag` records what the releaser had finished, so an
		// allocator can refuse to hand memory to someone who would race its previous
		// owner. The defaults ignore both, so allocators with no such notion need no
		// changes; only callers that care pass them.
		virtual std::optional<AllocatorHandle> TryAllocate(uint64 size, uint64 align, const AllocSyncTag* /*constraint*/)
		{
			return TryAllocate(size, align);
		}

		virtual void Free(AllocatorHandle& handle, const AllocSyncTag& /*tag*/)
		{
			Free(handle);
		}

		virtual bool isEmpty() const = 0;
		virtual void Reset() = 0;

		virtual uint64 get_max_usage() const = 0;
		virtual uint64 get_size() const = 0;
	};

	// First-fit block allocator over one contiguous region.
	//
	// Free blocks can remember WHEN their previous owner finished with them (Free with
	// a tag), so that TryAllocate with a constraint only ever hands a range to a
	// requester guaranteed to run after that point. That is for GPU transient memory:
	// recycling a range for a consumer on another queue with no fence in between
	// corrupts memory and faults the device, and the usual fix (inserting a barrier) is
	// exactly what we want to avoid — so an unusable block is simply skipped and the
	// search moves on, which lands the caller on other memory (or, via PagedAllocator,
	// a fresh page). Without tags and constraints it is an ordinary allocator.
	class BlockAllocator : public Allocator
	{
	public:
		using Handle = AllocatorHandle;

		BlockAllocator(uint64 size = std::numeric_limits<uint64>::max());
		BlockAllocator(uint64 start_region, uint64 end_region);

		uint64 get_max_usage() const override;
		uint64 get_size() const override;

		std::optional<Handle> TryAllocate(uint64 size, uint64 align = 1) override final;
		std::optional<Handle> TryAllocate(uint64 size, uint64 align, const AllocSyncTag* constraint) override final;

		void Free(Handle& handle) override;
		void Free(Handle& handle, const AllocSyncTag& tag) override;

		void Reset() override;
		bool isEmpty() const override;

	private:
		struct span
		{
			uint64 begin = 0;
			uint64 end   = 0;   // inclusive

			bool operator<(const span& s) const { return begin < s.begin; }
		};

		using owner_map = std::map<uint64, std::pair<uint64, AllocSyncTag>>;   // begin -> {end, tag}

		const uint64 start_region;
		const uint64 end_region;

		uint64 max_usage = 0;
		uint64 reset_id  = 0;

		// Neighbouring free spans are always merged into one.
		std::set<span> free_spans;

		// Who last owned which bytes, recorded per tagged release and kept deliberately
		// apart from the free list: merging free space cannot touch these, and a
		// candidate placement is simply checked against whatever records it overlaps.
		owner_map owners;

		void reset_spans();
		void release(Handle& handle, const AllocSyncTag* tag);

		// First record that could overlap `begin`.
		owner_map::iterator first_overlapping(uint64 begin);

		// Is [begin,end] safe for this requester? Every record it overlaps has to be
		// satisfied — after merging a candidate can straddle several. Records from
		// older epochs can never constrain anyone again, so they are dropped on sight.
		bool placement_allowed(uint64 begin, uint64 end, const AllocSyncTag& requester);

		// Ownership records only describe memory that is free; drop the part just
		// handed out, keeping the head/tail slivers (same previous owner).
		void drop_owner_records(uint64 begin, uint64 end);
	};

	class LinearAllocator : public Allocator
	{
		const uint64 start_region;
		const uint64 end_region;
		uint64 offset;
	public:
		using Handle = AllocatorHandle;

		LinearAllocator(uint64 size = std::numeric_limits<uint64>::max());
		LinearAllocator(uint64 start_region, uint64 end_region);

		uint64 get_max_usage() const override;
		uint64 get_size() const override;
		bool isEmpty() const override;

		std::optional<Handle> TryAllocate(uint64 size, uint64 align = 1) override final;
		void Free(Handle& handle) override;
		void Reset() override;
	};

	template<class T> class TypedHandle;

	template<class T>
	class DataProvider
	{
		friend class TypedHandle<T>;
		virtual void Free(TypedHandle<T>& handle) = 0;
	public:
		T& acquire(uint64 offset)
		{
			return acquire(offset, 1)[0];
		}

		virtual std::span<T> acquire(uint64 offset, uint64 size) = 0;
		virtual void write(uint64 offset, std::vector<T>& v) = 0;
	};

	template<class T>
	class TypedHandle
	{
		DataProvider<T>* provider = nullptr;
	public:
		AllocatorHandle handle;

		TypedHandle() = default;
		TypedHandle(AllocatorHandle& handle, DataProvider<T>* provider) : provider(provider), handle(handle) {}

		operator bool()
		{
			return provider;
		}

		uint64 get_offset() const { return handle.get_offset(); }
		uint64 get_size() const { return handle.get_size(); }

		uint64 get_offset_in_bytes() const { return handle.get_offset() * sizeof(T); }
		uint64 get_size_in_bytes() const { return handle.get_size() * sizeof(T); }

		std::span<T> acquire()
		{
			return provider->acquire(handle.get_offset(), handle.get_size());
		}

		std::span<T> acquire_one(uint64 offset)
		{
			return provider->acquire(handle.get_offset() + offset, 1);
		}

		std::span<T> acquire(uint64 size)
		{
			return provider->acquire(handle.get_offset(), size);
		}

		void write(uint64 offset, std::vector<T>& r)
		{
			return provider->write(handle.get_offset() + offset, r);
		}

		std::vector<T> map()
		{
			return std::vector<T>(handle.get_size());
		}

		// One element, to be written back with write(offset, ...).
		std::vector<T> map(uint64 /*offset*/)
		{
			return std::vector<T>(1);
		}

		void Free()
		{
			if (provider) provider->Free(*this);
		}
	};

	template<class T, class AllocatorType>
	class DataAllocator : private AllocatorType, public DataProvider<T>
	{
		std::mutex m;
	public:
		using Handle = TypedHandle<T>;

		DataAllocator(uint64 count) : AllocatorType(count) {}

		Handle Allocate(uint64 count)
		{
			std::lock_guard<std::mutex> g(m);
			auto handle = AllocatorType::Allocate(count);
			return Handle(handle, this);
		}

		void Free(Handle& handle)
		{
			std::lock_guard<std::mutex> g(m);

			on_free(handle.get_offset(), handle.get_offset() + handle.get_size());
			handle.handle.Free();
		}

		uint64 get_max_usage()
		{
			return AllocatorType::get_max_usage();
		}

		virtual void moveBlock(uint64 /*from*/, uint64 /*to*/) {}
		virtual void on_free(uint64 /*from*/, uint64 /*to*/) {}
	};
}
