export module GUI:Debug.TimerWatcher;
import :ScrollContainer;
import :Label;
import :Tree;

//#include "GUI/Elements/Tree.h"
 /*
export namespace GUI
{
	namespace Elements
	{
		namespace Debug
		{
			class TimedLabel : public label
			{
				std::chrono::time_point<std::chrono::system_clock>  last_time;

				void think(float dt) override;
			public:
				using ptr = s_ptr<TimedLabel>;
				using wptr = w_ptr<TimedLabel>;

				TimedLabel* set(TimedBlock* timer);
			};

			class TimeCreator : public TreeCreator<TimedBlock>
			{
			public:
				virtual void init_element(TreeElement<TimedBlock>* tree, TimedBlock* elem) override;
			};

			class TimerWatcher : public  GUI::Elements::TreeView<TimedBlock>
			{
			public:
				using ptr = s_ptr<TimerWatcher>;

				TimerWatcher();
			};
		}
	}
}			  */