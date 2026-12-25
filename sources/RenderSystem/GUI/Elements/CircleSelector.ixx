export module GUI:CircleSelector;
import :Image;
import :Skin;

export namespace GUI
{
	namespace Elements
	{
	
		class CircleSelector : public Image
		{
			bool movable = false;
			Image::ptr center;
		public:
		
			
			using ptr = s_ptr<CircleSelector>;
			using wptr = w_ptr<CircleSelector>;

		
			//virtual void draw(Context& c) override;
			CircleSelector();
			events::event<float2> on_change;

			virtual bool on_mouse_move(vec2 pos) override;


			virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;

			void set_value(float2);
		};


	}
}
