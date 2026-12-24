export module Core:Tasks;

import :Events;
import :Singleton;
import stl.core;

export
{
	class task_info
	{
	public:
		task_info(std::wstring);
		virtual ~task_info();
		using ptr = std::shared_ptr<task_info>;

		std::wstring name;
		bool active = true;
		events::prop<float> percent;
	};

	class task_info_manager : public singleton<task_info_manager>
	{
		friend class task_info;
	public:
		events::event<task_info*> on_start_task;
		events::event<task_info*> on_end_task;
		events::event<task_info*> on_change_task;

		std::shared_ptr<task_info> create_task(std::wstring name);
	};
}
