module GUI:FlowSystem;

::FlowGraph::Window::ptr FlowGraph::FlowSystem::Desc::create()
{
    return create_func();
}

FlowGraph::FlowSystem::FlowSystem()
{
    register_node<::FlowGraph::Window>("comment");
}

std::vector<FlowGraph::FlowSystem::Desc>& FlowGraph::FlowSystem::get_all()
{
    return creators;
}
