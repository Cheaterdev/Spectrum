export module GUI:FlowGraph.Comment;

import :ScrollContainer;
import :CheckBox;
import :Resizable;
import :FlowGraph.ComponentWindow;

export namespace GUI
{
    namespace Elements
    {
        namespace FlowGraph
        {


            class Comment : public Resizable, public Selectable
            {
                    Label::ptr label_text;
                    Dragger::ptr title_bar;
                    Resizer::ptr resiz;

                    Button::ptr close_button;
                    ::FlowGraph::Window* wnd;

                    friend class Canvas;

                    Canvas* canva;
                    std::vector<Base::ptr> inner_components;

                public:


                    using ptr = s_ptr<Comment>;
                    using wptr = w_ptr<Comment>;

                    virtual void draw(Context& c) override;
                    Comment(Canvas* canva, ::FlowGraph::Window* wnd);

                    virtual void on_pos_changed(const vec2& r) override;

                    virtual void on_size_changed(const vec2& r) override;

                    virtual bool test(vec2 from, vec2 to) override;

                    virtual bool test(vec2 at) override;

                    virtual void on_touch() override;
                    virtual void on_child_touched(Base::ptr child) override;

                    virtual bool test_full(vec2 from, vec2 to) override;

                    virtual void think(float dt) override;

            };


        }
    }
}