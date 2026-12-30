module HAL:SlotID;

import Core;

// A function's static, not a global: the lists are globals of other files, which can be constructed first.
static std::unordered_map<SlotID, SlotInfo>& registered_slots()
{
	static std::unordered_map<SlotID, SlotInfo> slots;
	return slots;
}

SlotList::SlotList(std::initializer_list<SlotInfo> slots)
{
	for (const auto& slot : slots)
	{
		auto [it, added] = registered_slots().emplace(slot.id, slot);
		if (!added && it->second.name != slot.name)
			throw std::runtime_error("slots " + std::string(slot.name) + " and " + std::string(it->second.name) + " have the same id, rename one");
	}
}

std::optional<SlotID> get_slot(std::string_view slot_name)
{
	const auto id = make_slot_id(slot_name);
	auto it = registered_slots().find(id);
	if (it == registered_slots().end() || it->second.name != slot_name)
		return std::nullopt;
	return id;
}

uint get_table_index(SlotID id)
{
	auto it = registered_slots().find(id);
	return it == registered_slots().end() ? -1 : it->second.table_index;
}

std::string get_slot_name(SlotID id)
{
	auto it = registered_slots().find(id);
	return it == registered_slots().end() ? "UNKNOWN" : std::string(it->second.name);
}
