export module HAL:SlotID;

import Core;

export
{
	// The CRC32 of the name of the slot's struct. Saved in shader caches and, with them, in baked materials,
	// so the values must not change.
	enum class SlotID : uint {};

	constexpr SlotID make_slot_id(std::string_view name)
	{
		return SlotID{ operator""_crc32(name.data(), name.size()) };
	}

	// The engine's root signature is this many 32-bit constants. Each carries the offset of one table; the `slot`
	// declarations in the .prism files say which table uses which.
	constexpr uint root_constant_count = 16;

	template<uint N>
	struct RootConstant
	{
		static_assert(N < root_constant_count, "a slot in a .prism file has a number the root signature doesn't have");
		static constexpr uint ID = N;
	};

	struct SlotInfo
	{
		std::string_view name;
		SlotID id;
		uint table_index;
	};

	// Adds slots to the lookups below. Prism generates one, as a global, for every part of the solution that has
	// slots: they are all there before main() starts, and only read after that.
	struct SlotList
	{
		SlotList(std::initializer_list<SlotInfo> slots);
	};

	std::optional<SlotID> get_slot(std::string_view slot_name);
	uint get_table_index(SlotID id);
	std::string get_slot_name(SlotID id);
}

namespace HAL
{
	// Does nothing. It is in the file with the HAL's generated lists, which the linker would drop from the engine's
	// library if nothing called into it.
	void link_generated_lists();
}
