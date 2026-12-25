	export module GUI:ScrollContainer;
import :Base;
import :ScrollBar;


export namespace GUI
{
	namespace Elements
	{

		class ScrollContainer : public Base
		{
		public:
			GUI::Elements::ScrollBar::ptr vert;
			GUI::Elements::ScrollBar::ptr hor;
			GUI::Base::ptr filled;
			GUI::Base::ptr over_filled;
			bool allow_overflow = false;
			vec2 speed;
			vec2 fling_velocity;   // dp/s, set when a touch drag is released; decays in think()
		public:
			GUI::Base::ptr contents;

			using ptr = s_ptr<ScrollContainer>;
			using wptr = w_ptr<ScrollContainer>;
			bool draw_background;
			bool auto_size = false;
			ScrollContainer();

			void add_child(Base::ptr obj) override;

			void remove_child(Base::ptr obj) override;

			virtual void resized();

			virtual sizer update_layout(sizer r, float scale) override;

		
			virtual void moving(vec2 pos);

			// Two-finger pinch over the content: ratio is the distance change since the last call,
			// center is in pixels; ended is set once when the fingers lift.
			virtual void on_pinch(vec2 center, float ratio, bool ended) {}


			virtual	bool on_wheel(MouseWheel type, float value, vec2 pos) override;


			virtual void think(float dt) override;


		};

	}

}