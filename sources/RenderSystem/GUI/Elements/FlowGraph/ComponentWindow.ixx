export module GUI:FlowGraph.ComponentWindow;

import :Label;
import :Button;
import :Resizer;

import Core;


export namespace GUI
{
    namespace Elements
    {
        namespace FlowGraph
        {
			class ComponentWindow;
			class VisualGraph
			{
            public:
                float4 color = float4(31, 63, 85, 255) / 255.0f;;
				friend class ComponentWindow;
			protected:
				virtual GUI::Base::ptr create_editor_window();
			};
			class Selectable
            {
                public:
                    bool selected = false;

                    virtual bool test(vec2 at);
                    virtual bool test(vec2 from, vec2 to);
                    virtual bool test_full(vec2 from, vec2 to);
            };
            class LinkItem;
            class Canvas;

            enum class WindowType : int
            {
                Node, GraphIn, GraphOut
            };

            class ComponentWindow : public Base, public Selectable
            {
                    Label::ptr label_text;
                    Dragger::ptr title_bar;
                    Resizer::ptr resiz;

                    Base::ptr contents_left;
                    Base::ptr contents_right;
                    Base::ptr contents_preview;
                    //    base::ptr preview;

                    Button::ptr close_button;
                    ::FlowGraph::Node* node = nullptr;

                    VisualGraph* visual_graph = nullptr;

                    friend class Canvas;
                    WindowType type;
                    Canvas* canva;
                    Skin::Window skin;
                    GUI::Glow* glow = nullptr;   // in the effect stack; lit while selected
                public:


                    using ptr = s_ptr<ComponentWindow>;
                    using wptr = w_ptr<ComponentWindow>;

                    virtual void draw(Context& c) override;
                    // Syncs the selection glow: `selected` is set from several
                    // places in canvas, so it is mirrored once per frame here.
                    virtual void on_pre_render(Context& c) override;
                    ComponentWindow(Canvas* canva, ::FlowGraph::Node* node, WindowType type);

                    s_ptr<LinkItem> add_input(::FlowGraph::Parameter* p);
                    s_ptr<LinkItem> add_output(::FlowGraph::Parameter* p);

                    //	LinkItem::ptr remove_input(::FlowGraph::Parameter*p);
                    //	LinkItem::ptr remove_output(::FlowGraph::Parameter*p);

                    virtual void on_touch() override;
                    virtual void on_child_touched(Base::ptr child) override;

                    virtual void on_pos_changed(const vec2& r) override;
                    virtual bool test(vec2 from, vec2 to) override;

                    virtual bool test(vec2 at) override;

                    virtual bool test_full(vec2 from, vec2 to) override;

                    virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;

                    virtual void think(float dt) override;

            };



        }
    }
}