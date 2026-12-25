export module GUI:FlowGraph.FlowManager;

import :ScrollContainer;
import :TabControl;
import :FlowGraph.Canvas;

import Core;

export namespace GUI
{
    namespace Elements
    {
        namespace FlowGraph
        {
            class Manager : public Base, public singleton<Manager>
            {
                    std::map<::FlowGraph::Graph::ptr, TabButton::ptr> canvases;
                    LinkItem::ptr edit;
                    friend class singleton<Manager>;
                    Manager();

                public:
                    using ptr = s_ptr<Manager>;
                    std::map<::FlowGraph::Graph::ptr, TabButton::ptr> get_all();


                

                    void on_edit(LinkItem::ptr item);

                    template <class T = ::FlowGraph::Graph>
                    TabButton::ptr create_graph()
                    {
                        Canvas::ptr canva(new Canvas(this));
                        s_ptr<T> g(new T());
                        canva->init(g.get());
                        g->name = "some graph";
                        TabButton::ptr but(new TabButton());
                        but->get_label()->text = g->name;
                        but->page = canva;
                        canvases[g] = but;
                        return but;
                    }

                    // "Edit in new tab" for a subgraph node -- adds g as a
                    // new page in whichever TabControl from is already
                    // hosted in (found via canvases/register_tab below).
                    void add_graph(::FlowGraph::Graph::ptr from, ::FlowGraph::Graph::ptr g);

                    // Just builds the graph's editor content (a canvas) --
                    // no tab_button, no dock/window of its own. The caller
                    // decides how/where to host it (add_page on whatever
                    // TabControl makes sense -- see on_open_tab below) and
                    // should call register_tab() with the result so "edit in
                    // new tab" above and the settings-panel wrapping in
                    // main.cpp's Canvas::on_open can still find it.
                    Canvas::ptr create_canvas(::FlowGraph::Graph::ptr g);

                    // Records which tab a graph ended up in, once the caller
                    // has added its canvas (from create_canvas) as a page.
                    void register_tab(::FlowGraph::Graph::ptr g, TabButton::ptr tab);

                    // Set by the app (main.cpp) to add a graph's canvas as a
                    // page in the center dock, the same place its own "Debug
                    // Graph" menu item opens FrameGraphDebug -- instead of
                    // each call site building its own floating window/dock.
                    // Takes just (name, content); the app decides the
                    // TabControl. Left null (falls back to a floating
                    // window) for contexts without that app-level dock,
                    // e.g. tests.
                    static inline std::function<TabButton::ptr(std::string, Base::ptr)> on_open_tab;


            };

        }
    }
}