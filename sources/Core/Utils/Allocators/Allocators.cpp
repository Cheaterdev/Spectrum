module Core:Allocators;

import :Debug;
import :Utils;
import :Math;
import stl.core;

// ---- AllocatorHandle --------------------------------------------------------

AllocatorHandle::AllocatorHandle(const MemoryInfo& info, Allocator* owner) : info(info), owner(owner)
{
}

uint64 AllocatorHandle::get_offset() const
{
	return info.offset;
}

uint64 AllocatorHandle::get_size() const
{
	return info.size;
}

AllocatorHandle::operator bool() const
{
	return !!owner;
}

uint64 AllocatorHandle::get_reset_id() const
{
	return info.reset_id;
}

Allocator* AllocatorHandle::get_owner() const
{
	return owner;
}

void AllocatorHandle::Free()
{
	if (owner) owner->Free(*this);
}

void AllocatorHandle::FreeAndClear()
{
	Free();
	owner = nullptr;
}

// ---- AllocSyncTag -----------------------------------------------------------

bool AllocSyncTag::stale_for(const AllocSyncTag& requester) const
{
	return epoch == 0 || epoch < requester.epoch;
}

bool AllocSyncTag::satisfied_by(const AllocSyncTag& requester) const
{
	if (stale_for(requester)) return true;

	for (size_t i = 0; i < MaxLanes; i++)
		if (lane[i] > requester.lane[i]) return false;

	return true;
}

// ---- BlockAllocator ---------------------------------------------------------

BlockAllocator::BlockAllocator(uint64 size) : BlockAllocator(0, size)
{
}

BlockAllocator::BlockAllocator(uint64 start_region, uint64 end_region)
	: start_region(start_region), end_region(end_region)
{
	reset_spans();
}

void BlockAllocator::reset_spans()
{
	free_spans.clear();
	owners.clear();

	if (start_region < end_region)
		free_spans.insert(span{ start_region, end_region - 1 });
}

BlockAllocator::owner_map::iterator BlockAllocator::first_overlapping(uint64 begin)
{
	auto it = owners.upper_bound(begin);
	if (it != owners.begin())
	{
		auto prev = std::prev(it);
		if (prev->second.first >= begin) return prev;
	}
	return it;
}

bool BlockAllocator::placement_allowed(uint64 begin, uint64 end, const AllocSyncTag& requester)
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

void BlockAllocator::drop_owner_records(uint64 begin, uint64 end)
{
	for (auto it = first_overlapping(begin); it != owners.end() && it->first <= end; )
	{
		const uint64       rec_begin = it->first;
		const uint64       rec_end   = it->second.first;
		const AllocSyncTag tag       = it->second.second;

		it = owners.erase(it);

		if (rec_begin < begin) owners.emplace(rec_begin, std::make_pair(begin - 1, tag));
		if (rec_end   > end)   it = std::next(owners.emplace(end + 1, std::make_pair(rec_end, tag)).first);
	}
}

uint64 BlockAllocator::get_max_usage() const
{
	return max_usage;
}

uint64 BlockAllocator::get_size() const
{
	return end_region - start_region;
}

std::optional<BlockAllocator::Handle> BlockAllocator::TryAllocate(uint64 size, uint64 align)
{
	return TryAllocate(size, align, nullptr);
}

std::optional<BlockAllocator::Handle> BlockAllocator::TryAllocate(uint64 size, uint64 align, const AllocSyncTag* constraint)
{
	ASSERT_SINGLETHREAD

	if (size == 0)
		return Handle(MemoryInfo(start_region, 0, reset_id), this);

	for (auto it = free_spans.begin(); it != free_spans.end(); ++it)
	{
		const uint64 begin = Math::roundUp(it->begin, align);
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
		return Handle(MemoryInfo(begin, size, reset_id), this);
	}

	return std::nullopt;
}

void BlockAllocator::Free(Handle& handle)
{
	release(handle, nullptr);
}

void BlockAllocator::Free(Handle& handle, const AllocSyncTag& tag)
{
	release(handle, &tag);
}

void BlockAllocator::release(Handle& handle, const AllocSyncTag* tag)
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

void BlockAllocator::Reset()
{
	ASSERT_SINGLETHREAD

	reset_id++;
	max_usage = 0;
	reset_spans();
}

bool BlockAllocator::isEmpty() const
{
	ASSERT_SINGLETHREAD

	return free_spans.size() == 1
		&& free_spans.begin()->begin == start_region
		&& free_spans.begin()->end == end_region - 1;
}

// ---- LinearAllocator --------------------------------------------------------

LinearAllocator::LinearAllocator(uint64 size) : LinearAllocator(0, size)
{
}

LinearAllocator::LinearAllocator(uint64 start_region, uint64 end_region)
	: start_region(start_region), end_region(end_region), offset(start_region)
{
}

uint64 LinearAllocator::get_max_usage() const
{
	return offset;
}

uint64 LinearAllocator::get_size() const
{
	return end_region - start_region;
}

bool LinearAllocator::isEmpty() const
{
	ASSERT_SINGLETHREAD
	return offset == start_region;
}

std::optional<LinearAllocator::Handle> LinearAllocator::TryAllocate(uint64 size, uint64 align)
{
	ASSERT_SINGLETHREAD
	const uint64 begin = Math::roundUp(offset, align);

	if (begin + size > end_region)
		return std::nullopt;

	offset = begin + size;
	return Handle(MemoryInfo(begin, size, 0), this);
}

void LinearAllocator::Free(Handle&)
{
	// Memory comes back all at once, with Reset().
}

void LinearAllocator::Reset()
{
	ASSERT_SINGLETHREAD
	offset = start_region;
}
