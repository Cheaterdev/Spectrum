export module HAL:UsedSlots;

import Core;
import :Enums;

// On its own, away from :Slots, so that shaders and pipelines do not wait for resources and views to compile.
export
{
	class UsedSlots
	{

	public:
		std::set<SlotID> slots_usage;
		void merge(SlotID id)
		{
			slots_usage.insert(id);

		}


		void merge(UsedSlots& other)
		{
			slots_usage.insert(other.slots_usage.begin(), other.slots_usage.end());

		}
		void clear()
		{
			slots_usage.clear();
		}
		bool uses(SlotID id)const
		{
			return slots_usage.contains(id);
		}
		bool empty() const
		{
			return slots_usage.empty();
		}
	private:
		SERIALIZE()
		{
			ar& NVP(slots_usage);
		}
	};
}
