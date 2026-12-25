export module GUI:FlowGraph.Canvas;

import :ScrollContainer;
import :CheckBox;
import :Button;
import :FlowGraph.Comment;

export namespace GUI
{
    namespace Elements
    {
        namespace FlowGraph
        {

            class Manager;
            enum class LinkType : int
            {
                LinkIn, LinkOut
            };
            class LinkItem: public CheckBox
            {
                public:
                    using ptr = s_ptr<LinkItem>;
                    using wptr = w_ptr<LinkItem>;

                    bool inserted = false;
                    float beam_time = 0;
                    bool beaming = false;
                    LinkType type;
                    ::FlowGraph::Parameter* p;
                    Base::wptr line;
                    bool can_delete = false;
                    LinkItem();

                    virtual bool need_drag_drop() override;

                    virtual bool can_accept(DragNDropPackage::ptr) override;

                    virtual bool on_drop(DragNDropPackage::ptr, vec2) override;

                    void update();

                    virtual void on_dragdrop_start(DragNDropPackage::ptr) override;

                    virtual void on_dragdrop_end() override;

                    virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;

            };

            struct LinkSpline : public Selectable
            {

                using ptr = s_ptr<LinkSpline>;
                using wptr = w_ptr<LinkSpline>;


                LinkItem::ptr from;
                LinkItem::ptr to;

                vec4 color;

                vec2 p1, p2, p3, p4;

                float phase = 0;

                void set_selected(bool value);
                bool test(vec2 from, vec2 to) override;

                bool test(vec2 p) override;

                void update(float dt);
            };

            class Canvas : public ScrollContainer, public ::FlowGraph::GraphListener
            {
                    std::map<::FlowGraph::Node*, ComponentWindow::ptr > nodes;
                    std::map<::FlowGraph::Parameter*, LinkItem::ptr > links;
                    std::map<::FlowGraph::Parameter*, ComponentWindow::ptr> link_node;
                    std::map<::FlowGraph::Window*, Comment::ptr > windows;


                    std::vector<LinkSpline::ptr> linking;
                    float scale_speed = 0;
                    vec2 wheel_pos;


                    Base::ptr selection;
                    Base::ptr toolbar;

                    Base::ptr comments;
                    vec2 select_pos;

                public:
                    Manager* main_manager;
                    ::FlowGraph::Graph* g;

                             ComponentWindow::ptr graph_in;
                    ComponentWindow::ptr graph_out;
                    virtual void draw(Context& c) override;

                    using ptr = s_ptr<Canvas>;
                    using wptr = w_ptr<Canvas>;
                    Canvas(Manager* main_manager);
                    virtual ~Canvas();
                    //virtual void set_skin(Renderer_ptr skin) override;
                    virtual void on_add(Base* parent) override;
                    virtual void on_remove() override;

                    // Fired once when a graph finishes opening into a canvas
                    // (end of init()) and once when that canvas is destroyed.
                    // Passes the canvas itself (not just its graph) so a
                    // handler can attach a child widget (e.g. a settings
                    // panel), not just react. Generic on purpose -- this is
                    // GUI-layer code with no knowledge of Materials -- so
                    // app-layer code (main.cpp) can react (e.g. attach/detach
                    // a Materials::MaterialPreviewSession, add a settings
                    // panel) without a module cycle.
                    static inline std::function<void(Canvas*)> on_open;
                    static inline std::function<void(Canvas*)> on_close;

                    void init(::FlowGraph::Graph* g);

                    virtual void on_register(::FlowGraph::Window*) override;

                    virtual void on_remove(::FlowGraph::Window*) override;

                    virtual void on_add_input(::FlowGraph::Parameter*) override;

                    virtual void on_remove_input(::FlowGraph::Parameter*) override;

                    virtual void on_add_output(::FlowGraph::Parameter*) override;

                    virtual void on_remove_output(::FlowGraph::Parameter*) override;

                    virtual void on_link(::FlowGraph::Parameter*,  ::FlowGraph::Parameter*) override;
                    virtual void on_unlink(::FlowGraph::Parameter*, ::FlowGraph::Parameter*) override;

                    virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;

                    virtual void on_key_action(KeyAction action, KeyCode key, KeyMods mods) override;


                    virtual	bool on_wheel(MouseWheel type, float value, vec2 pos) override;

                    virtual void think(float dt) override;

                    virtual bool on_mouse_move(vec2 pos) override;

                    void on_move(ComponentWindow* w, vec2 dt);

                    void on_start_drag(Comment* w);
                    void on_move(Comment* w, vec2 dt);
                    void on_select(ComponentWindow* w);

                    void on_select();

                    virtual bool can_accept(DragNDropPackage::ptr) override;

                    virtual bool on_drop(DragNDropPackage::ptr, vec2) override;
            };

        }

    }

}