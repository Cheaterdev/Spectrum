module Graphics:Streaming;

import :Streaming;

import Core;
import HAL;

namespace Streaming
{
	// Erases element i in O(1); the order of `loading` and `orphans` does not matter.
	template <class T>
	static void swap_remove(std::vector<T>& v, size_t i)
	{
		if (i + 1 != v.size())
			v[i] = std::move(v.back());
		v.pop_back();
	}

	Streamer::Streamer(Backend& backend, uint32_t max_page_ids, Policy policy)
		: backend(backend)
		, policy(policy)
	{
		page_refs.resize(max_page_ids);
	}

	Streamer::~Streamer()
	{
		stop();
	}

	void Streamer::stop()
	{
		{
			std::lock_guard<std::mutex> g(queue_mutex);
			stopping = true;
		}
		wake.notify_all();
		if (thread.joinable())
			thread.join();
	}

	void Streamer::start()
	{
		if (!thread.joinable())
			thread = std::thread([this] { run(); });
	}

	void Streamer::submit(Requests&& requests)
	{
		{
			std::lock_guard<std::mutex> g(queue_mutex);
			queue.push_back(std::move(requests));
			if (queue.size() > 2)
				queue.pop_front();
		}
		wake.notify_one();
	}

	// `count` more slots with memory: the released ones come back first, then new numbers.
	void Streamer::grow(uint32_t count)
	{
		while (count && !released_slots.empty())
		{
			const uint32_t slot = released_slots.back();
			released_slots.pop_back();
			backend.restore_slot(slot);
			free_slots.push_back(slot);
			count--;
		}

		if (count)
		{
			const uint32_t first = static_cast<uint32_t>(pool_size);
			backend.allocate_pool(count);
			pool_size += count;

			// The lowest new slot is taken first.
			for (uint32_t slot = static_cast<uint32_t>(pool_size); slot-- > first;)
				free_slots.push_back(slot);
		}

		// The new slots' memory is mapped by the next prepare(); until that list is done DirectStorage must not write them.
		pool_version++;
		pool_map_pending = true;
		pool_mapped_flag = false;
	}

	void Streamer::ensure_pool(uint32_t count)
	{
		const uint32_t live = static_cast<uint32_t>(pool_size - released_slots.size());
		if (count > live)
			grow(count - live);
	}

	void Streamer::ensure_free(uint32_t count)
	{
		if (free_slots.size() < count)
			grow(static_cast<uint32_t>(count - free_slots.size()));
	}

	// Free slots kept for the next loads, so a steady trickle of them does not make and free memory every frame.
	static constexpr size_t slot_chunk = 16;
	static constexpr size_t slot_slack = 4 * slot_chunk;

	void Streamer::trim_pool()
	{
		if (!on_demand)
			return;

		// What the budget can still take, up to the slack, is kept free; the rest of the free slots only hold memory.
		const size_t room = std::min<size_t>(evictable_in_use() < budget ? budget - evictable_in_use() : 0, slot_slack);
		if (free_slots.size() <= room)
			return;

		// Highest numbers go: the pool's memory was taken in numbered order, so whole heap pages empty out.
		std::sort(free_slots.begin(), free_slots.end(), std::greater<uint32_t>());
		const size_t surplus = free_slots.size() - room;
		for (size_t i = 0; i < surplus; i++)
		{
			backend.release_slot(free_slots[i]);
			released_slots.push_back(free_slots[i]);
		}
		free_slots.erase(free_slots.begin(), free_slots.begin() + surplus);
	}


	void Streamer::add(Resource& resource)
	{
		const uint32_t base = static_cast<uint32_t>(resource.page_id_base());
		resources.push_back(&resource);
		for (uint32_t p = 0; p < resource.states.size(); p++)
			page_refs[base + p] = { &resource, p };
	}

	void Streamer::remove(Resource& resource)
	{
		changed.erase(&resource);

		auto it = std::find(resources.begin(), resources.end(), &resource);
		if (it == resources.end())
			return;
		resources.erase(it);

		// A loading page's read may still be on its way into the slot, or (between process()'s two locked steps) not
		// even started: the slot waits for it as an orphan instead of retiring now.
		if (resource.loading_pages)
		{
			for (size_t i = 0; i < loading.size();)
			{
				if (loading[i].resource != &resource)
				{
					i++;
					continue;
				}
				Loading& l = loading[i];
				orphans.push_back({ resource.states[l.page].slot, l.ticket, l.started, std::move(l.load) });
				swap_remove(loading, i);
			}
			resource.loading_pages = 0;
		}

		const uint32_t base = static_cast<uint32_t>(resource.page_id_base());
		for (uint32_t p = 0; p < resource.states.size(); p++)
		{
			PageState& state = resource.states[p];
			if (state.slot != invalid_slot)
			{
				if (state.status != PageState::Status::Loading)
					retiring.push_back(state.slot);
				if (resource.streamed)
				{
					streamed_in_use--;
					if (resource.is_root(p))
						streamed_roots--;
				}
			}
			page_refs[base + p] = {};
		}
	}

	uint32_t Streamer::take_slot()
	{
		const uint32_t slot = free_slots.back();
		free_slots.pop_back();
		return slot;
	}

	uint32_t Streamer::load_root(Resource& resource, uint32_t page)
	{
		ASSERT(!free_slots.empty());
		PageState& state = resource.states[page];
		state.slot = take_slot();
		state.status = PageState::Status::Resident;
		state.last_touched = current_epoch;
		if (resource.streamed)
		{
			streamed_in_use++;
			streamed_roots++;
		}

		// Shown at once, so it cannot wait for a read: all three steps here, under the caller's lock.
		Backend::LoadPlan plan = backend.plan_load(resource, page, state.slot, false);
		ASSERT(!plan.from_file);
		std::span<Backend::LoadPlan> one(&plan, 1);
		backend.start_loads(one);
		backend.finish_loads(one);

		sync_flags(resource, page);
		return state.slot;
	}

	void Streamer::sync_flags(Resource& resource, uint32_t page)
	{
		const PageState& state = resource.states[page];
		uint32_t flags = 0;
		if (state.status == PageState::Status::Loading)
			flags |= flag_loading;
		if (state.status == PageState::Status::Resident && !resource.is_root(page) && state.resident_children == 0)
			flags |= flag_evictable;
		backend.set_flags(resource, page, flags, state.last_touched);
	}

	Stats Streamer::stats()
	{
		std::lock_guard<std::mutex> g(m);
		Stats out;
		out.pool_pages = static_cast<uint32_t>(pool_size - released_slots.size());
		out.free_pages = static_cast<uint32_t>(free_slots.size());
		out.loading_pages = static_cast<uint32_t>(loading.size());
		out.loads = loads;
		out.file_loads = file_loads;
		out.evictions = evictions;
		out.snapshots = requests_done;
		out.wanted = last_wanted;
		out.dropped = dropped_requests;
		return out;
	}

	void Streamer::prepare(HAL::CommandList::ptr& list)
	{
		// The page-table writes of the changes made since the last prepare are in this list: draws recorded after it see the new cut.
		for (Resource* resource : changed)
			resource->generation.fetch_add(1, std::memory_order_relaxed);
		changed.clear();

		std::weak_ptr<Streamer> weak = weak_from_this();

		if (pool_map_pending)
		{
			// This list carries the pool's mapping; once it is done DirectStorage may write the slots, unless the pool
			// has grown since: that growth's mapping is in a later list.
			pool_map_pending = false;
			list->on_done([weak, version = pool_version]
			{
				auto self = weak.lock();
				if (!self)
					return;
				std::lock_guard<std::mutex> g(self->m);
				if (version == self->pool_version)
					self->pool_mapped_flag = true;
			});
		}

		if (!retiring.empty())
		{
			// The table writes above hide these slots from every frame recorded after this list; the frames
			// already submitted may still be reading them, and they all finish before this list does.
			retiring_inflight += retiring.size();
			list->on_done([weak, slots = std::move(retiring)]
			{
				auto self = weak.lock();
				if (!self)
					return;
				std::lock_guard<std::mutex> g(self->m);
				self->free_slots.insert(self->free_slots.end(), slots.begin(), slots.end());
				self->retiring_inflight -= slots.size();
				self->trim_pool();
			});
			retiring.clear();
		}
	}

	void Streamer::run()
	{
		for (;;)
		{
			Requests requests;
			bool have_requests = false;
			{
				// While loads are in flight it wakes without requests too, to show pages whose reads have finished; idle,
				// only a request or stop() wakes it. has_loading is an atomic because `m` must not be taken here (a
				// holder of `m` may be calling submit(), which takes queue_mutex), and only this thread ever sets it true.
				std::unique_lock<std::mutex> lock(queue_mutex);
				const auto ready = [&] { return stopping || !queue.empty(); };
				if (has_loading.load())
					wake.wait_for(lock, std::chrono::milliseconds(2), ready);
				else
					wake.wait(lock, ready);
				if (stopping)
					return;
				if (!queue.empty())
				{
					requests = std::move(queue.front());
					queue.pop_front();
					have_requests = true;
				}
			}

			if (have_requests)
			{
				process(requests);
			}
			else
			{
				std::lock_guard<std::mutex> g(m);
				if (!loading.empty() || !orphans.empty())
					publish();
			}
		}
	}

	// One set of requests: start loading what the draw wanted and lacked, making room from the idle pages the GPU found.
	void Streamer::process(const Requests& requests)
	{
		PROFILE(L"streamer");

		std::vector<Backend::LoadPlan> plans;
		uint64_t first_ticket = 0;
		{
			PROFILE(L"streamer_plan");
			std::lock_guard<std::mutex> g(m);
			if (!plan_loads(requests, plans, first_ticket))
				return;
		}

		// The reads start with the mutex free, so prepare() on the render thread does not wait for the disk. remove()
		// may run meanwhile: the plans own what their IO touches, and finish_loads() sorts out whose resource is gone.
		{
			PROFILE(L"streamer_start_loads");
			backend.start_loads(plans);
		}

		{
			PROFILE(L"streamer_finish_loads");
			std::lock_guard<std::mutex> g(m);
			finish_loads(plans, first_ticket);
			publish();
		}
	}

	// process() with the mutex held, up to the plans: false when there is nothing for start_loads (publish has run).
	bool Streamer::plan_loads(const Requests& requests, std::vector<Backend::LoadPlan>& plans, uint64_t& first_ticket)
	{
		victims = requests.victims;
		dropped_requests += requests.dropped;

		std::vector<Want> wanted;
		for (const Want& want : requests.wanted)
		{
			if (want.id >= page_refs.size() || !page_refs[want.id].resource)
				continue;

			const PageRef& ref = page_refs[want.id];
			if (ref.resource->states[ref.page].status == PageState::Status::Missing)
				wanted.push_back(want);
		}
		last_wanted = static_cast<uint32_t>(wanted.size());
		requests_done++;

		std::sort(wanted.begin(), wanted.end(), [](const Want& a, const Want& b) { return a.priority > b.priority; });

		// Each wanted page with its missing ancestors ahead of it.
		std::vector<PageRef> order;
		std::unordered_set<uint32_t> queued;
		auto add = [&](auto&& self, Resource& resource, uint32_t page) -> void
		{
			if (resource.states[page].status != PageState::Status::Missing)
				return;
			if (!queued.insert(static_cast<uint32_t>(resource.page_id_base() + page)).second)
				return;
			for (uint32_t parent : resource.states[page].parents)
				self(self, resource, parent);
			order.push_back({ &resource, page });
		};
		for (const Want& w : wanted)
		{
			if (order.size() >= policy.max_loads_per_snapshot)
				break;
			add(add, *page_refs[w.id].resource, page_refs[w.id].page);
		}

		// What streamed pages may still take. Slots already on their way back (hidden, waiting for their frames to
		// finish) are no longer counted in it.
		if (evictable_in_use() > budget)
			evict(evictable_in_use() - budget, requests.epoch, true);

		const size_t available = evictable_in_use() < budget ? budget - evictable_in_use() : 0;
		if (order.size() > available)
			evict(order.size() - available, requests.epoch);

		if (on_demand)
		{
			// Memory for the loads about to start, a chunk at a time, never past what the budget allows.
			const size_t room = evictable_in_use() < budget ? budget - evictable_in_use() : 0;
			const size_t need = std::min(order.size(), room);
			if (free_slots.size() < need)
			{
				const size_t chunks = (need - free_slots.size() + slot_chunk - 1) / slot_chunk;
				grow(static_cast<uint32_t>(std::min(chunks * slot_chunk, room - free_slots.size())));
			}
		}

		first_ticket = next_ticket;
		for (const PageRef& ref : order)
		{
			if (free_slots.empty() || evictable_in_use() >= budget)
				break;

			PageState& state = ref.resource->states[ref.page];
			state.slot = take_slot();
			streamed_in_use++;
			state.status = PageState::Status::Loading;
			Backend::LoadPlan plan = backend.plan_load(*ref.resource, ref.page, state.slot, true);
			if (plan.from_file)
				file_loads++;
			sync_flags(*ref.resource, ref.page);
			ref.resource->loading_pages++;
			loading.push_back({ ref.resource, ref.page, next_ticket++, false, {} });
			plans.push_back(std::move(plan));
			loads++;
		}
		if (!plans.empty())
			has_loading.store(true);

		if (plans.empty())
		{
			publish();
			return false;
		}
		return true;
	}

	// The plans are back from start_loads: each goes to its loading entry, or to its orphan when remove() let go of the
	// resource meanwhile. Only the live ones are the backend's to finish.
	void Streamer::finish_loads(std::vector<Backend::LoadPlan>& plans, uint64_t first_ticket)
	{
		std::vector<size_t> live_at;
		std::vector<Backend::LoadPlan> live;
		for (size_t i = 0; i < loading.size(); i++)
		{
			if (loading[i].started)
				continue;
			const uint64_t index = loading[i].ticket - first_ticket;
			ASSERT(index < plans.size());
			live_at.push_back(i);
			live.push_back(std::move(plans[index]));
		}

		for (Orphan& orphan : orphans)
		{
			if (orphan.started)
				continue;
			const uint64_t index = orphan.ticket - first_ticket;
			ASSERT(index < plans.size());
			orphan.load = std::move(plans[index]);
			orphan.started = true;
		}

		backend.finish_loads(live);

		for (size_t k = 0; k < live_at.size(); k++)
		{
			loading[live_at[k]].load = std::move(live[k]);
			loading[live_at[k]].started = true;
		}
	}

	// Whether a started load's bytes are where they go.
	static bool load_done(Backend::LoadPlan& load)
	{
		return !load.from_file || (load.poll ? load.poll() : load.waiter.is_completed());
	}

	// Shows every loaded page whose parents are shown, parents first.
	void Streamer::publish()
	{
		for (size_t i = 0; i < orphans.size();)
		{
			if (!orphans[i].started || !load_done(orphans[i].load))
			{
				i++;
				continue;
			}
			retiring.push_back(orphans[i].slot);
			swap_remove(orphans, i);
		}

		bool progress = true;
		while (progress)
		{
			progress = false;
			for (size_t i = 0; i < loading.size();)
			{
				Loading& item = loading[i];
				PageState& state = item.resource->states[item.page];

				if (!item.started || !load_done(item.load))
				{
					i++;
					continue;
				}

				bool parents_shown = true;
				for (uint32_t parent : state.parents)
					parents_shown = parents_shown && item.resource->states[parent].status == PageState::Status::Resident;

				if (!parents_shown)
				{
					i++;
					continue;
				}

				Resource& resource = *item.resource;
				const uint32_t page = item.page;
				resource.loading_pages--;
				swap_remove(loading, i);

				backend.show(resource, page, state.slot);
				state.status = PageState::Status::Resident;
				state.last_touched = current_epoch;
				changed.insert(&resource);
				sync_flags(resource, page);
				for (uint32_t parent : state.parents)
				{
					resource.states[parent].resident_children++;
					sync_flags(resource, parent);
				}

				progress = true;
			}
		}

		has_loading.store(!loading.empty() || !orphans.empty());
	}

	// Hides up to `count` of the GPU's idle pages, least recently reached first, to make room. Their slots return to
	// the pool once the frames that may still read them are done (prepare).
	void Streamer::evict(size_t count, uint32_t epoch, bool any)
	{
		struct Candidate
		{
			uint32_t last_touched;
			PageRef ref;
		};
		std::vector<Candidate> candidates;

		// Every slot the budget counts belongs to a page still loading: nothing resident could go, so a pool over its
		// budget stays so without a scan of every page of every resource each request set.
		if (evictable_in_use() <= loading.size())
		{
			if (!any)
				victims.clear();
			return;
		}

		if (any)
		{
			for (Resource* resource : resources)
				for (uint32_t page = 0; resource->streamed && page < resource->states.size(); page++)
				{
					const PageState& state = resource->states[page];
					if (state.status == PageState::Status::Resident && !resource->is_root(page) && state.resident_children == 0)
						candidates.push_back({ state.last_touched, { resource, page } });
				}
		}

		// The GPU decided from flags that may be a frame or two old, so each one is checked again.
		for (const Victim& victim : victims)
		{
			if (any || victim.id >= page_refs.size() || !page_refs[victim.id].resource)
				continue;

			const PageRef& ref = page_refs[victim.id];
			const PageState& state = ref.resource->states[ref.page];
			if (state.status == PageState::Status::Resident && !ref.resource->is_root(ref.page)
				&& state.resident_children == 0 && victim.last_touched + policy.eviction_age < epoch)
				candidates.push_back({ victim.last_touched, ref });
		}

		std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.last_touched < b.last_touched; });

		for (size_t i = 0; i < std::min(count, candidates.size()); i++)
		{
			Resource& resource = *candidates[i].ref.resource;
			const uint32_t page = candidates[i].ref.page;
			PageState& state = resource.states[page];

			backend.hide(resource, page);
			changed.insert(&resource);

			retiring.push_back(state.slot);
			streamed_in_use--;
			state.slot = invalid_slot;
			state.status = PageState::Status::Missing;
			sync_flags(resource, page);
			for (uint32_t parent : state.parents)
			{
				resource.states[parent].resident_children--;
				sync_flags(resource, parent);
			}
			evictions++;
		}

		// What was used is gone from the pool; the next request set brings fresh candidates.
		if (!any)
			victims.clear();
	}

	namespace
	{
		// The layout of the buffer the GPU compacts the feedback into; must match shaders/streaming/stream_compact.hlsl.
		constexpr uint32_t request_buckets = 16;
		constexpr uint32_t bucket_capacity = 32;
		constexpr uint32_t evict_capacity = 128;
		constexpr uint32_t out_request_overflow = 16;
		constexpr uint32_t out_evict_count = 17;
		constexpr uint32_t out_requests = 32;
		constexpr uint32_t out_evicts = out_requests + request_buckets * bucket_capacity * 2;
		constexpr uint32_t out_dwords = out_evicts + evict_capacity * 2;
	}

	GpuFeedback::GpuFeedback(HAL::Device& device, uint32_t max_page_ids, std::weak_ptr<Streamer> streamer)
		: streamer(std::move(streamer))
		, wanted(device, size_t(max_page_ids) * 2, HAL::CounterType::None, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess)
		, page_flags(device, size_t(max_page_ids) * 2, HAL::CounterType::None, HAL::ResFlags::ShaderResource)
		, stream_out(device, out_dwords, HAL::CounterType::None, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess)
	{
	}

	void GpuFeedback::set_flags(uint32_t page_id, uint32_t flags, uint32_t shown_epoch)
	{
		flag_singles.push_back({ page_id, { flags, shown_epoch } });
	}

	void GpuFeedback::clear_range(uint32_t first, uint32_t count)
	{
		const uint32_t end = first + count;
		std::erase_if(flag_singles, [&](const auto& single) { return single.first >= first && single.first < end; });
		flag_writes.push_back({ first, std::vector<uint32_t>(size_t(count) * 2, 0) });
	}

	void GpuFeedback::prepare(HAL::CommandList::ptr& list, const HAL::StructuredBufferView<uint>& page_slots, uint32_t page_count,
		uint32_t epoch, uint32_t eviction_age, std::function<void(Requests&&)> sink)
	{
		if (!flag_writes.empty() || !flag_singles.empty())
		{
			PROFILE(L"stream_flag_writes");

			// Ranges first, then the singles recorded after them; for the same page id the last single wins, so keep only that.
			std::stable_sort(flag_singles.begin(), flag_singles.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
			size_t kept = 0;
			for (size_t i = 0; i < flag_singles.size(); i++)
				if (i + 1 == flag_singles.size() || flag_singles[i + 1].first != flag_singles[i].first)
					flag_singles[kept++] = flag_singles[i];
			flag_singles.resize(kept);

			const uint64_t base = page_flags.desc.offset;
			std::vector<HAL::CopyContext::BufferWrite> writes;
			writes.reserve(flag_writes.size() + flag_singles.size());
			for (const FlagWrite& write : flag_writes)
				writes.push_back({ base + uint64_t(write.first) * 2 * sizeof(uint32_t), std::as_bytes(std::span<const uint32_t>(write.dwords)) });
			for (const auto& single : flag_singles)
				writes.push_back({ base + uint64_t(single.first) * 2 * sizeof(uint32_t), std::as_bytes(std::span<const uint32_t>(single.second)) });
			list->get_copy().update_buffer_batch(page_flags.resource.get(), writes);

			flag_writes.clear();
			flag_singles.clear();
		}

		auto owner = streamer.lock();
		if (!owner || !owner->running() || page_count == 0)
			return;

		PROFILE(L"stream_compact");

		// The feedback stays on the GPU: one thread per page id picks out the pages that were wanted and are
		// missing, and the idle ones that can go, and only those lists are read back.
		auto& compute = list->get_compute();
		compute.set_signature(Layouts::DefaultLayout);
		compute.clear(stream_out);

		Slots::StreamGpu::StreamCompact compact;
		compact.GetRequests() = wanted.structured_buffer;
		compact.GetPage_slots() = page_slots.structured_buffer;
		compact.GetPage_flags() = page_flags.structured_buffer;
		compact.GetResult() = stream_out;
		compact.GetPage_count() = page_count;
		compact.GetEpoch() = epoch;
		compact.GetEviction_age() = eviction_age;
		compute.set(compact);
		compute.set_pipeline<PSOS::StreamGpu::StreamCompact>();
		compute.dispatch((int)math::divide_by_multiple(page_count, 64u), 1, 1);

		list->get_copy().read_buffer(stream_out.resource.get(), 0, uint64_t(out_dwords) * sizeof(uint32_t),
			[weak = streamer, epoch, sink = std::move(sink)](std::span<std::byte> bytes)
			{
				auto owner = weak.lock();
				if (!owner || bytes.size() < out_dwords * sizeof(uint32_t))
					return;

				const uint32_t* data = reinterpret_cast<const uint32_t*>(bytes.data());

				Requests requests;
				requests.epoch = epoch;
				requests.dropped = data[out_request_overflow];
				for (uint32_t bucket = 0; bucket < request_buckets; bucket++)
					for (uint32_t i = 0, n = std::min(data[bucket], bucket_capacity); i < n; i++)
					{
						const uint32_t entry = out_requests + (bucket * bucket_capacity + i) * 2;
						requests.wanted.push_back({ data[entry], data[entry + 1] });
					}
				for (uint32_t i = 0, n = std::min(data[out_evict_count], evict_capacity); i < n; i++)
				{
					const uint32_t entry = out_evicts + i * 2;
					requests.victims.push_back({ data[entry], data[entry + 1] });
				}
				if (sink)
					sink(std::move(requests));
				else
					owner->submit(std::move(requests));
			});
	}
}
