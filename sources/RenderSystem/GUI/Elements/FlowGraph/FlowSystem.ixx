export module GUI:FlowSystem;


import Core;
export namespace FlowGraph
{

    class FlowSystem : public singleton<FlowSystem>
    {
            friend class singleton<FlowSystem>;
            class Desc
            {
                    friend class FlowSystem;

                    std::function<::FlowGraph::Window::ptr()> create_func;
                public:
                    std::string name;

                    ::FlowGraph::Window::ptr create();
            };

            std::vector<Desc> creators;
            FlowSystem();
        public:


            template<class T>
            bool register_node(std::string name)
            {
                Desc d;
                d.name = name;
                d.create_func = [name]()->::FlowGraph::Window::ptr
                {
                    auto res = T::create_default();
                    res->name = name;
                    return res; };
                creators.push_back(d);
                return true;
            }


            template<class T>
            bool register_node(std::string name,  T f)
            {
                Desc d;
                d.name = name;
                d.create_func = f;
                creators.push_back(d);
                return true;
            }



            std::vector<Desc>& get_all();
    };
}