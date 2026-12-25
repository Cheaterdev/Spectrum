module GUI:Debug.TaskViewer;
import :Label;
import :Button;

namespace GUI
{
    namespace Elements
    {
        namespace Debug
        {


            TaskViewer::TaskViewer()
            {
                draw_helper = true;
                task_info_manager::get().on_start_task.register_handler(this, [this](task_info * task)
                {
					GUI::Base::ptr row(new GUI::Base);

					row->docking = Dock::Top;

					row->width_size = SizeType::MatchChildren;
					row->height_size = SizeType::MatchChildren;



                    GUI::Elements::Label::ptr task_name(new GUI::Elements::Label);
                    task_name->text = convert(task->name);
                    task_name->docking = GUI::Dock::Left;
                   

					GUI::Elements::Label::ptr task_percent(new GUI::Elements::Label);
					task_percent->docking = GUI::Dock::Left;

					task_percent->margin = {0,0,20,0};
				
					

					GUI::Elements::Button::ptr butt_stop(new GUI::Elements::Button);
					butt_stop->docking = GUI::Dock::Left;

					butt_stop->on_click = [task](Button::ptr) {
						task->active = false;
					};

					butt_stop->size = { 50,50 };
					row->add_child(task_percent);
					row->add_child(butt_stop);
					row->add_child(task_name);
				
					task->percent.register_change(row.get(),[this, task_percent](float p)
					{
						run_on_ui([task_percent,p]() {
							task_percent->text = std::to_string(int(p * 100));

						});
				
					});

						run_on_ui([this, row, task]()
					{
						std::lock_guard<std::mutex> g(m);
						auto&& elem = tasks[task];
						elem = row;
						contents->add_child(elem);
					});
                });
                task_info_manager::get().on_end_task.register_handler(this, [this](task_info * task)
                {
                    run_on_ui([this, task]()
                    {
                        std::lock_guard<std::mutex> g(m);
                        auto&& elem = tasks[task];

                        if (elem)
                            elem->remove_from_parent();

                        elem = nullptr;
                    });
                });
            }

        }
    }

}