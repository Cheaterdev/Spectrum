module Core:Allocators;

import :Debug;
import :Utils;
import :Math;
import stl.core;

// ---- allocator_handle --------------------------------------------------------

allocator_handle::allocator_handle(const memory_info& info, allocator* owner) : info(info), owner(owner)
{
}

uint64 allocator_handle::get_offset() const
{
	return info.offset;
}

uint64 allocator_handle::get_size() const
{
	return info.size;
}

allocator_handle::operator bool() const
{
	return !!owner;
}

uint64 allocator_handle::get_reset_id() const
{
	return info.reset_id;
}

allocator* allocator_handle::get_owner() const
{
	return owner;
}

void allocator_handle::free()
{
	if (owner) owner->free(*this);
}

void allocator_handle::free_and_clear()
{
	free();
	owner = nullptr;
}

// ---- alloc_sync_tag -----------------------------------------------------------

bool alloc_sync_tag::stale_for(const alloc_sync_tag& requester) const
{
	return epoch == 0 || epoch < requester.epoch;
}

bool alloc_sync_tag::satisfied_by(const alloc_sync_tag& requester) const
{
	if (stale_for(requester)) return true;

	for (size_t i = 0; i < max_lanes; i++)
		if (lane[i] > requester.lane[i]) return false;

	return true;
}

// ---- block_allocator ---------------------------------------------------------

block_allocator::block_allocator(uint64 size) : block_allocator(0, size)
{
}

block_allocator::block_allocator(uint64 start_region, uint64 end_region)
	: start_region(start_region), end_region(end_region)
{
	reset_spans();
}

void block_allocator::reset_spans()
{
	free_spans.clear();
	owners.clear();

	if (start_region < end_region)
		free_spans.insert(span{ start_region, end_region - 1 });
}

block_allocator::owner_map::iterator block_allocator::first_overlapping(uint64 begin)
{
	auto it = owners.upper_bound(begin);
	if (it != owners.begin())
	{
		auto prev = std::prev(it);
		if (prev->second.first >= begin) return prev;
	}
	return it;
}

bool block_allocator::placement_allowed(uint64 begin, uint64 end, const alloc_sync_tag& requester)
{
	for (auto it = first_overlapping(begin); it != owners.end() && it->first <= end; )
	{
		if (it->second.second.stale_for(requester))
		{
			it = owners.erase(it);
			continue;
		}

		if (!it->second.second.satisfied_by(requester)) return false;
		++it;
	}

	return true;
}

void block_allocator::drop_owner_records(uint64 begin, uint64 end)
{
	for (auto it = first_overlapping(begin); it != owners.end() && it->first <= end; )
	{
		const uint64       rec_begin = it->first;
		const uint64       rec_end   = it->second.first;
		const alloc_sync_tag tag       = it->second.second;

		it = owners.erase(it);

		if (rec_begin < begin) owners.emplace(rec_begin, std::make_pair(begin - 1, tag));
		if (rec_end   > end)   it = std::next(owners.emplace(end + 1, std::make_pair(rec_end, tag)).first);
	}
}

uint64 block_allocator::get_max_usage() const
{
	return max_usage;
}

uint64 block_allocator::get_size() const
{
	return end_region - start_region;
}

std::optional<block_allocator::handle_type> block_allocator::try_allocate(uint64 size, uint64 align)
{
	return try_allocate(size, align, nullptr);
}

std::optional<block_allocator::handle_type> block_allocator::try_allocate(uint64 size, uint64 align, const alloc_sync_tag* constraint)
{
	ASSERT_SINGLETHREAD

	if (size == 0)
		return handle_type(memory_info(start_region, 0, reset_id), this);

	for (auto it = free_spans.begin(); it != free_spans.end(); ++it)
	{
		const uint64 begin = math::round_up(it->begin, align);
		const uint64 end   = begin + size - 1;
		if (begin < it->begin || end < begin || end > it->end) continue;

		// Skip memory whose previous owner this requester would race. Moving on
		// is the whole point: it relocates the allocation — to another span, or
		// (via PagedAllocator) another page — instead of forcing a barrier.
		if (constraint && !placement_allowed(begin, end, *constraint))
			continue;

		const span cur = *it;
		free_spans.erase(it);

		if (begin > cur.begin) free_spans.insert(span{ cur.begin, begin - 1 });
		if (end < cur.end)     free_spans.insert(span{ end + 1, cur.end });

		drop_owner_records(begin, end);

		max_usage = std::max(max_usage, end + 1);
		return handle_type(memory_info(begin, size, reset_id), this);
	}

	return std::nullopt;
}

void block_allocator::free(handle_type& handle)
{
	release(handle, nullptr);
}

void block_allocator::free(handle_type& handle, const alloc_sync_tag& tag)
{
	release(handle, &tag);
}

void block_allocator::release(handle_type& handle, const alloc_sync_tag* tag)
{
	ASSERT_SINGLETHREAD

	if (!handle || handle.get_reset_id() != reset_id) return;

	ASSERT(handle.get_owner() == this);
	if (!handle.get_size()) return;

	uint64 begin = handle.get_offset();
	uint64 end   = begin + handle.get_size() - 1;

	auto next = free_spans.lower_bound(span{ begin, 0 });

	// The free spans don't overlap each other, so the two neighbours are all there is to check.
	ASSERT(next == free_spans.end() || next->begin > end);                              // no double free
	ASSERT(next == free_spans.begin() || std::prev(next)->end < begin);

	// Remember who finished with these bytes, before merging them away.
	if (tag) owners.insert_or_assign(begin, std::make_pair(end, *tag));

	if (next != free_spans.end() && next->begin == end + 1)
	{
		end  = next->end;
		next = free_spans.erase(next);
	}

	if (next != free_spans.begin())
	{
		auto prev = std::prev(next);

		if (prev->end + 1 == begin)
		{
			begin = prev->begin;
			free_spans.erase(prev);
		}
	}

	free_spans.insert(span{ begin, end });
}

void block_allocator::reset()
{
	ASSERT_SINGLETHREAD

	reset_id++;
	max_usage = 0;
	reset_spans();
}

bool block_allocator::is_empty() const
{
	ASSERT_SINGLETHREAD

	return free_spans.size() == 1
		&& free_spans.begin()->begin == start_region
		&& free_spans.begin()->end == end_region - 1;
}

// ---- linear_allocator --------------------------------------------------------

linear_allocator::linear_allocator(uint64 size) : linear_allocator(0, size)
{
}

linear_allocator::linear_allocator(uint64 start_region, uint64 end_region)
	: start_region(start_region), end_region(end_region), offset(start_region)
{
}

uint64 linear_allocator::get_max_usage() const
{
	return offset;
}

uint64 linear_allocator::get_size() const
{
	return end_region - start_region;
}

bool linear_allocator::is_empty() const
{
	ASSERT_SINGLETHREAD
	return offset == start_region;
}

std::optional<linear_allocator::handle_type> linear_allocator::try_allocate(uint64 size, uint64 align)
{
	ASSERT_SINGLETHREAD
	const uint64 begin = math::round_up(offset, align);

	if (begin + size > end_region)
		return std::nullopt;

	offset = begin + size;
	return handle_type(memory_info(begin, size, 0), this);
}

void linear_allocator::free(handle_type&)
{
	// Memory comes back all at once, with reset().
}

void linear_allocator::reset()
{
	ASSERT_SINGLETHREAD
	offset = start_region;
}
