module Core:Tasks;

std::shared_ptr<task_info> task_info_manager::create_task(std::wstring name)
{
	auto task = std::make_shared<task_info>(name);
	return task;
}

task_info::task_info(std::wstring name)
{
	this->name = name;
	task_info_manager::get().on_start_task(this);
}

task_info::~task_info()
{
	task_info_manager::get().on_end_task(this);
}
