export module Test.Allocators;

#define TEST_MODULE_ID Allocators

export import Test.Framework;

import Core;

export namespace Test
{
	TEST(Core.Allocators, EverySlotIsUsable)
	{
		block_allocator allocator(8);
		std::set<uint64> offsets;

		for (int i = 0; i < 8; i++)
		{
			auto handle = allocator.try_allocate(1);
			ASSERT_TRUE(handle.has_value());
			offsets.insert(handle->get_offset());
		}

		ASSERT_EQ(offsets.size(), static_cast<size_t>(8));
		ASSERT_FALSE(allocator.try_allocate(1).has_value());
		ASSERT_EQ(allocator.get_max_usage(), static_cast<uint64>(8));
	}

	TEST(Core.Allocators, FreedSlotIsReused)
	{
		block_allocator allocator(8);
		std::vector<allocator_handle> handles;
		for (int i = 0; i < 8; i++)
			handles.push_back(*allocator.try_allocate(1));

		const uint64 offset = handles[3].get_offset();
		handles[3].free();

		auto again = allocator.try_allocate(1);
		ASSERT_TRUE(again.has_value());
		ASSERT_EQ(again->get_offset(), offset);
	}

	TEST(Core.Allocators, FreedNeighboursMerge)
	{
		block_allocator allocator(16);
		auto a = *allocator.try_allocate(4);
		auto b = *allocator.try_allocate(4);
		auto c = *allocator.try_allocate(4);
		auto d = *allocator.try_allocate(4);

		a.free();
		c.free();
		ASSERT_FALSE(allocator.try_allocate(12).has_value());

		b.free();   // joins the free blocks on both sides
		auto large = allocator.try_allocate(12);
		ASSERT_TRUE(large.has_value());
		ASSERT_EQ(large->get_offset(), static_cast<uint64>(0));

		large->free();
		d.free();
		ASSERT_TRUE(allocator.is_empty());
	}

	TEST(Core.Allocators, AlignmentLeavesTheGapFree)
	{
		block_allocator allocator(32);
		auto first = *allocator.try_allocate(1);
		auto aligned = allocator.try_allocate(8, 16);
		ASSERT_TRUE(aligned.has_value());
		ASSERT_EQ(aligned->get_offset(), static_cast<uint64>(16));

		auto gap = allocator.try_allocate(15);
		ASSERT_TRUE(gap.has_value());
		ASSERT_EQ(gap->get_offset(), static_cast<uint64>(1));

		first.free();
		aligned->free();
		gap->free();
		ASSERT_TRUE(allocator.is_empty());
	}

	TEST(Core.Allocators, HandlesFromBeforeAResetAreIgnored)
	{
		block_allocator allocator(8);
		auto old = *allocator.try_allocate(8);
		allocator.reset();

		auto current = allocator.try_allocate(8);
		ASSERT_TRUE(current.has_value());

		old.free();
		ASSERT_FALSE(allocator.try_allocate(1).has_value());
	}

	// Memory released on one queue goes to another queue only once that one has waited for it.
	TEST(Core.Allocators, ConstraintSkipsMemoryStillInUse)
	{
		block_allocator allocator(8);
		auto handle = *allocator.try_allocate(8);

		alloc_sync_tag released;
		released.epoch = 1;
		released.lane[0] = 5;
		allocator.free(handle, released);

		alloc_sync_tag behind;
		behind.epoch = 1;
		behind.lane[0] = 4;
		ASSERT_FALSE(allocator.try_allocate(8, 1, &behind).has_value());

		alloc_sync_tag after = behind;
		after.lane[0] = 5;
		auto taken = allocator.try_allocate(8, 1, &after);
		ASSERT_TRUE(taken.has_value());
		allocator.free(*taken, released);

		alloc_sync_tag next_frame;
		next_frame.epoch = 2;
		ASSERT_TRUE(allocator.try_allocate(8, 1, &next_frame).has_value());
	}

	TEST(Core.Allocators, RandomUseNeverOverlaps)
	{
		constexpr uint64 size = 256;
		block_allocator allocator(size);
		std::vector<allocator_handle> live;
		std::array<bool, size> used{};
		auto random = [state = 1ull]() mutable
		{
			state = state * 6364136223846793005ull + 1442695040888963407ull;
			return state >> 33;
		};

		auto release = [&](size_t index)
		{
			for (uint64 i = 0; i < live[index].get_size(); i++)
				used[live[index].get_offset() + i] = false;
			live[index].free();
			live.erase(live.begin() + index);
		};

		for (int step = 0; step < 5000; step++)
		{
			if (random() % 2 && !live.empty())
			{
				release(random() % live.size());
				continue;
			}

			auto handle = allocator.try_allocate(1 + random() % 16, 1ull << (random() % 4));
			if (!handle)
				continue;

			for (uint64 i = 0; i < handle->get_size(); i++)
			{
				ASSERT_FALSE(used[handle->get_offset() + i]);
				used[handle->get_offset() + i] = true;
			}
			live.push_back(*handle);
		}

		while (!live.empty())
			release(live.size() - 1);
		ASSERT_TRUE(allocator.is_empty());
	}
}
