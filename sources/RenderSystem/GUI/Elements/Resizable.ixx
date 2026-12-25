export module GUI:Resizable;
import :Base;
import :Resizer;


export namespace GUI
{
	namespace Elements
	{
		class Resizable : public Base
		{
		public:
			std::array<Resizer::ptr, 10> resizers;

			using ptr = s_ptr<Resizable>;
			using wptr = w_ptr<Resizable>;
		
			Resizable();

			void allow_resize(bool value);
		};
	}
}