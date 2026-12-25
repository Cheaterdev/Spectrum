module GUI:FlowGraph.FlowManager;

import :FlowGraph.Canvas;
import :Renderer;

namespace GUI::Elements::FlowGraph
{
	Manager::Manager()
	{
		visible = false;
	}

	std::map<::FlowGraph::Graph::ptr, TabButton::ptr> Manager::get_all()
	{
		return canvases;
	}

	void Manager::on_edit(LinkItem::ptr item)
	{
		if (edit)
		{
			auto l = edit->line.lock();
			if (l) l->draw_helper = false;
		}

		{
			auto l = item->line.lock();
			if (l) l->draw_helper = true;
		}

		edit = item;
	}

	void Manager::add_graph(::FlowGraph::Graph::ptr from, ::FlowGraph::Graph::ptr g)
	{
		auto owner_tab = canvases[from];
		if (!owner_tab) return;

		TabControl::ptr tabs = owner_tab->owner.lock();
		if (!tabs) return;

		auto canva = create_canvas(g);
		if (!canva) return;

		canvases[g] = tabs->add_page(g->name, canva);
	}

	Canvas::ptr Manager::create_canvas(::FlowGraph::Graph::ptr g)
	{
		if (!g) return nullptr;

		Canvas::ptr canva(new Canvas(this));
		canva->init(g.get());
		g->name = "some graph";
		return canva;
	}

	void Manager::register_tab(::FlowGraph::Graph::ptr g, TabButton::ptr tab)
	{
		canvases[g] = tab;
	}
}
