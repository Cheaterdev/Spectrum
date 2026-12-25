export module GUI:HorizontalLayout;
import :Base;

export namespace GUI
{
	namespace Elements
	{

		namespace BoxLayouts
		{
			class Horizontal : public Base
			{
			public:
				using ptr = s_ptr<Horizontal>;
				using wptr = w_ptr<Horizontal>;

				Horizontal();

				void on_bounds_changed(const rect &r) override;
				virtual sizer update_layout(sizer r,float scale) override;

		
				virtual void add_child(Base::ptr obj) override;

			};
		}
	
	}
}