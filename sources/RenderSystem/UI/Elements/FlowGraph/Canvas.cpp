module GUI:FlowGraph.Canvas;
import RenderSystem;

import windows;

import  :FlowGraph.FlowManager;

import :FlowSystem;
import :MenuList;
import :ScrollContainer;
import :Renderer;
import :Skin;
import Graphics;
import Generated.UI.Common;
import Generated.UI.PSO;
using namespace HAL;
GUI::Elements::FlowGraph::LinkItem::LinkItem()
{
	drag_listener = true;
	set_package("link_item");
	skin = Skin::get().default_option_box;
}

void GUI::Elements::FlowGraph::LinkItem::update()
{
	if (type == LinkType::LinkIn)
		inserted = !p->input_connections.empty();

	if (type == LinkType::LinkOut)
		inserted = !p->output_connections.empty();

	set_checked(inserted);
}

void GUI::Elements::FlowGraph::LinkSpline::set_selected(bool value)
{
	if (selected != value)
	{
		if (value)
			phase = 0;

		selected = value;
	}
}

namespace
{
	float2 cb_eval(float2 a, float2 b, float2 c, float2 d, float t)
	{
		float u = 1.0f - t;
		return u*u*u*a + 3.0f*u*u*t*b + 3.0f*u*t*t*c + t*t*t*d;
	}

	float2 cb_deriv(float2 a, float2 b, float2 c, float2 d, float t)
	{
		float u = 1.0f - t;
		return 3.0f*u*u*(b - a) + 6.0f*u*t*(c - b) + 3.0f*t*t*(d - c);
	}

	float2 cb_deriv2(float2 a, float2 b, float2 c, float2 d, float t)
	{
		return 6.0f*(1.0f - t)*(c - 2.0f*b + a) + 6.0f*t*(d - 2.0f*c + b);
	}

	float cb_dot(float2 a, float2 b) { return a.x*b.x + a.y*b.y; }

	class ToolbarPanel : public GUI::Base
	{
	public:
		ToolbarPanel()
		{
			// The buttons cover all but the 4 px padding, so they go glass too.
			add_effect<GUI::BackdropBlur>().glass_children = true;
			add_effect<GUI::Shadow>();
		}

		void draw(GUI::Base::Context& c) override
		{
			// Translucent over the blurred backdrop, so it reads as frosted glass.
			GUI::Texture bg = Skin::get().flow_window.inactive;
			bg.mul_color = float4(22, 28, 38, backdrop_active(c) ? 150 : 255) / 255.0f;
			c.renderer->draw(c, bg, get_render_bounds());
		}
	};

	// Recursive de Casteljau rect intersection — curve ⊆ convex hull ⊆ AABB of control polygon
	bool cb_vs_rect(float2 a, float2 b, float2 c, float2 d,
					float x0, float y0, float x1, float y1, int depth)
	{
		float2 mn = float2::min(float2::min(a, b), float2::min(c, d));
		float2 mx = float2::max(float2::max(a, b), float2::max(c, d));

		// Reject: control-polygon AABB entirely outside rect
		if (mx.x < x0 || mn.x > x1 || mx.y < y0 || mn.y > y1)
			return false;

		// Accept: control-polygon AABB entirely inside rect
		if (mn.x >= x0 && mx.x <= x1 && mn.y >= y0 && mx.y <= y1)
			return true;

		// At max depth the sub-curve AABB is tiny and still overlaps — treat as hit
		if (depth >= 8)
			return true;

		// Split at t = 0.5 with de Casteljau
		float2 ab   = (a + b) * 0.5f;
		float2 bc   = (b + c) * 0.5f;
		float2 cd   = (c + d) * 0.5f;
		float2 abc  = (ab + bc) * 0.5f;
		float2 bcd  = (bc + cd) * 0.5f;
		float2 abcd = (abc + bcd) * 0.5f;

		return cb_vs_rect(a, ab, abc, abcd, x0, y0, x1, y1, depth + 1) ||
			   cb_vs_rect(abcd, bcd, cd, d, x0, y0, x1, y1, depth + 1);
	}
}

bool GUI::Elements::FlowGraph::LinkSpline::test(vec2 from, vec2 to)
{
	return cb_vs_rect(p1, p2, p3, p4, from.x, from.y, to.x, to.y, 0);
}

bool GUI::Elements::FlowGraph::LinkSpline::test(vec2 p)
{
	constexpr float threshold    = 10.0f;
	constexpr float threshold_sq = threshold * threshold;

	// Quick reject using control-polygon AABB expanded by threshold
	float2 mn = float2::min(float2::min(p1, p2), float2::min(p3, p4));
	float2 mx = float2::max(float2::max(p1, p2), float2::max(p3, p4));
	if (p.x < mn.x - threshold || p.x > mx.x + threshold ||
		p.y < mn.y - threshold || p.y > mx.y + threshold)
		return false;

	// Coarse scan: 10 uniform samples to find approximate closest t
	float best_t   = 0.0f;
	float best_dsq = std::numeric_limits<float>::max();
	for (int i = 0; i <= 10; i++)
	{
		float t   = float(i) / 10.0f;
		float2 bt = cb_eval(p1, p2, p3, p4, t);
		float2 d  = bt - float2(p);
		float dsq = cb_dot(d, d);
		if (dsq < best_dsq) { best_dsq = dsq; best_t = t; }
	}

	// Newton refinement: minimise |B(t) - P|²
	// derivative = (B(t)-P)·B'(t), second derivative = |B'(t)|² + (B(t)-P)·B''(t)
	for (int iter = 0; iter < 4; iter++)
	{
		float2 bt  = cb_eval  (p1, p2, p3, p4, best_t);
		float2 bd  = cb_deriv (p1, p2, p3, p4, best_t);
		float2 bd2 = cb_deriv2(p1, p2, p3, p4, best_t);
		float2 diff = bt - float2(p);

		float num   = cb_dot(diff, bd);
		float denom = cb_dot(bd, bd) + cb_dot(diff, bd2);
		if (std::abs(denom) < 1e-6f) break;

		best_t = math::clamp(best_t - num / denom, 0.0f, 1.0f);
	}

	float2 closest = cb_eval(p1, p2, p3, p4, best_t);
	float2 d = closest - float2(p);
	return cb_dot(d, d) < threshold_sq;
}

void GUI::Elements::FlowGraph::LinkSpline::update(float dt)
{
	p1 = vec2(from->get_render_bounds().pos) + vec2(from->get_render_bounds().size) / 2;
	p4 = vec2(to->get_render_bounds().pos) + vec2(to->get_render_bounds().size) / 2;
	float d = abs(p1.x - p4.x);
	float delta = std::max(15.f, d) / 3;
	p2 = p1 + vec2(delta, 0);
	p3 = p4 - vec2(delta, 0);

	if (selected)
	{
		float l = 0.5f + 0.5f * sin(math::two_pi * (phase += dt));
		color = vec4(50, 150, 200, 255) / 255.0f * l + (1 - l) * vec4(16, 46, 100, 255) / 255.0f;
	}

	else
		color = vec4(26, 96, 146, 255) / 255.0f;
}

void GUI::Elements::FlowGraph::Canvas::on_remove()
{
	ScrollContainer::on_remove();
}

void GUI::Elements::FlowGraph::Canvas::draw(Context& c)
{
	g->cam_pos = contents->pos;
	c.renderer->flush(c);
	auto clip = c.scissors;
	// ui_clipping alone ignores scissors set by ancestors (self/child scissor), so the
	// splines would spill out of them; narrow the active scissor instead of replacing it.
	c.command_list->get_graphics().set_scissors(sizer_long(intersect(sizer(c.scissors), sizer(c.ui_clipping))));

	Slots::UI::FlowGraph graph_data;
	graph_data.GetSize() = vec4(render_bounds->size, user_ui->size.get());
	graph_data.GetOffset_size() = vec4(contents->pos.get(), 1.0f / contents->scale, 0);
	graph_data.GetInv_pixel() = vec2(1, 1) / user_ui->size.get();
	c.command_list->get_graphics().set(graph_data);

	c.renderer->draw(c, RenderSystem::get().get_device().get_engine_pso_holder().get_pso<PSOS::UI::CanvasBack>(), get_render_bounds());

	if (linking.size())
	{
		c.renderer->flush(c);
		int count = 0;

		std::vector<Table::UI::VSLine> vertexes;
		vertexes.resize(4 * linking.size());

		for (auto& l : linking)
		{
			auto& p = *l;
			p.update(c.delta_time);
			vertexes[4 * count + 0].pos = p.p1 / user_ui->size.get();
			vertexes[4 * count + 0].color = p.color;
			vertexes[4 * count + 1].pos = p.p2 / user_ui->size.get();
			vertexes[4 * count + 1].color = p.color;
			vertexes[4 * count + 2].pos = p.p3 / user_ui->size.get();
			vertexes[4 * count + 2].color = p.color;
			vertexes[4 * count + 3].pos = p.p4 / user_ui->size.get();
			vertexes[4 * count + 3].color = p.color;
			count++;
		}

		c.command_list->get_graphics().set_pipeline<PSOS::UI::CanvasLines>();
		c.command_list->get_graphics().set_topology(HAL::PrimitiveTopologyType::PATCH, HAL::PrimitiveTopologyFeed::LIST, false, 4);

		auto data = c.command_list->place_data(sizeof(Table::UI::VSLine) * vertexes.size(), sizeof(Table::UI::VSLine));
		c.command_list->write<Table::UI::VSLine>(data, vertexes);

		auto view = data.resource->create_view<HAL::StructuredBufferView<Table::UI::VSLine>>(*c.command_list, StructuredBufferViewDesc{ (uint)data.resource_offset, (uint)data.size,CounterType::None });
		{
			Slots::UI::LineRender linedata;
			linedata.GetVb() = view;
			c.command_list->get_graphics().set(linedata);
		}
		c.command_list->get_graphics().draw(count * 4, 0);
	}

	c.command_list->get_graphics().set_scissors(clip);
}

void GUI::Elements::FlowGraph::Canvas::on_register(::FlowGraph::Window* w)
{
	::FlowGraph::Node* node = dynamic_cast<::FlowGraph::Node*>(w);

	if (node)
	{
		if (node == g)
		{
			graph_in = std::make_shared<GUI::Elements::FlowGraph::ComponentWindow>(this, node, WindowType::GraphIn);
			graph_out = std::make_shared<GUI::Elements::FlowGraph::ComponentWindow>(this, node, WindowType::GraphOut);
			add_child(graph_in);
			add_child(graph_out);
			return;
		}

		if (!(node->get_graph() == g))
			return;

		if (node->pos == vec2(10, 10))
			g->place_node(node);

		auto elem = std::make_shared<GUI::Elements::FlowGraph::ComponentWindow>(this, node, WindowType::Node);
		nodes[node] = (elem);
		run_on_ui([this, elem]() {   add_child(elem); });
	}

	else
	{
		if (!(w->get_graph() == g))
			return;

		auto elem = std::make_shared<GUI::Elements::FlowGraph::Comment>(this, w);
		windows[w] = elem;
		run_on_ui([this, elem]() {     comments->add_child(elem); });
	}
}

void GUI::Elements::FlowGraph::Canvas::on_remove(::FlowGraph::Window* w)
{
	::FlowGraph::Node* node = dynamic_cast<::FlowGraph::Node*>(w);

	if (node)
	{
		if (node == g)
		{
			return;
		}

		if (!(node->get_graph() == g || node == g))
			return;

		run_on_ui([this, node]()
			{
				auto elem = nodes[node];
				elem->fade_close();
				nodes.erase(node);
			});
	}

	else
	{
		if (!(w->get_graph() == g || w == g))
			return;

		run_on_ui([this, w]()
			{
				auto elem = windows[w];
				elem->fade_close();
				windows.erase(w);
			});
	}
}

void GUI::Elements::FlowGraph::Canvas::on_add_input(::FlowGraph::Parameter* p)
{
	run_on_ui([this, p]()
		{
			auto node = p->owner;

			if (node == g)
			{
				links[p] = graph_in->add_output(p);
				link_node[p] = graph_in;
				return;
			}

			if (!(node->get_graph() == g || node == g))
				return;

			auto elem = nodes[node];
			links[p] = elem->add_input(p);
			link_node[p] = elem;
		});
}

void GUI::Elements::FlowGraph::Canvas::on_remove_input(::FlowGraph::Parameter* p)
{
	run_on_ui([this, p]()
		{
			auto node = p->owner;

			if (!(node->get_graph() == g || node == g))
				return;

			auto l = links[p]->line.lock();

			if (l)l->remove_from_parent();
			links[p] = nullptr;
		});
}

void GUI::Elements::FlowGraph::Canvas::on_add_output(::FlowGraph::Parameter* p)
{
	run_on_ui([this, p]()
		{  auto node = p->owner;

	if (node == g)
	{
		links[p] = graph_out->add_input(p);
		link_node[p] = graph_out;
		return;
	}

	if (!(node->get_graph() == g || node == g))
		return;

	auto elem = nodes[node];
	links[p] = elem->add_output(p);
	link_node[p] = elem;
		});
}

void GUI::Elements::FlowGraph::Canvas::on_remove_output(::FlowGraph::Parameter* p)
{
	run_on_ui([this, p]()
		{
			auto node = p->owner;

			if (!(node->get_graph() == g || node == g))
				return;

			auto l = links[p]->line.lock();

			if (l)
				l->remove_from_parent();
			links[p] = nullptr;
		});
}

void GUI::Elements::FlowGraph::Canvas::on_link(::FlowGraph::Parameter* p1, ::FlowGraph::Parameter* p2)
{
	run_on_ui([this, p1, p2]()
		{
			LinkItem::ptr pp1, pp2;
			pp1 = links[p1];
			pp2 = links[p2];

			if (!pp1 || !pp2)
				return;

			LinkSpline::ptr s(new LinkSpline());
			s->from = pp1;
			s->to = pp2;
			linking.push_back(s);
			pp2->update();
			pp1->update();
		});
}

void GUI::Elements::FlowGraph::Canvas::on_unlink(::FlowGraph::Parameter* p1, ::FlowGraph::Parameter* p2)
{
	run_on_ui([this, p1, p2]()
		{
			LinkItem::ptr pp1, pp2;
			pp1 = links[p1];
			pp2 = links[p2];

			if (!pp1 || !pp2)
				return;

			auto it = std::find_if(linking.begin(), linking.end(), [pp1, pp2](const LinkSpline::ptr& s)
				{
					return pp1 == s->from && pp2 == s->to;
				});

			if (it != linking.end())
				linking.erase(it);

			pp2->update();
			pp1->update();
		});
}

bool GUI::Elements::FlowGraph::Canvas::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
{
	if (action == MouseAction::Down && button == MouseButton::Left)
	{
		select_pos = (pos - vec2(contents->get_render_bounds().pos)) / contents->scale;
		selection->pos = select_pos;
		selection->size = { 0, 0 };
		selection->visible = true;
		set_movable(true);
	}

	if (selection->visible && (action == MouseAction::Up || action == MouseAction::Cancel) && button == MouseButton::Left)
	{
		if (selection->size->x > 5 && selection->size->y > 5)
			on_select();
		else
		{
			bool f = false;

			for (auto it = linking.rbegin(); it != linking.rend(); ++it)
			{
				auto& p = *it;

				if (!f)
				{
					f = p->test(pos);
					p->selected = f;
				}

				else
					p->selected = false;
			}

			for (auto n : nodes)
			{
				if (!f)
				{
					f = n.second->test(pos);
					n.second->selected = f;
				}

				else
					n.second->selected = false;
			}

			if (!f)
			{
				f = graph_in->test(pos);
				graph_in->selected = f;
			}

			else
				graph_in->selected = false;

			if (!f)
			{
				f = graph_out->test(pos);
				graph_out->selected = f;
			}

			else
				graph_out->selected = false;
		}

		selection->visible = false;
		set_movable(false);
	}

	if (action == MouseAction::Up && button == MouseButton::Right)
	{
		user_ui->close_menus();
		MenuList::ptr menu(new MenuList());
		auto& nodes = ::FlowGraph::FlowSystem::get().get_all();
		vec2 t = (pos - vec2(contents->get_render_bounds().pos)) / contents->scale;

		// A '/' in a registered name nests the entry in submenus
		// ("MaterialX/math/add_float" -> MaterialX > math > add_float);
		// names without one stay at the top level in registration order.
		std::map<std::string, MenuList::ptr> submenus;

		for (auto& n : nodes)
		{
			auto nptr = &n;

			std::vector<std::string> parts;
			std::stringstream name_stream(n.name);
			std::string part;

			while (std::getline(name_stream, part, '/'))
				parts.push_back(part);

			if (parts.empty())
				continue;

			MenuList::ptr parent = menu;
			std::string path;

			for (size_t i = 0; i + 1 < parts.size(); i++)
			{
				path += parts[i] + "/";
				auto it = submenus.find(path);

				if (it == submenus.end())
					it = submenus.emplace(path, parent->add_item(parts[i])->get_menu()).first;

				parent = it->second;
			}

			parent->add_item(parts.back())->on_click = [nptr, t, this](MenuListElement::ptr e)
			{
				::FlowGraph::Window::ptr node = nptr->create();

				if (node)
				{
					node->pos = t;
					g->register_node(node);
				}
			};
		}

		menu->pos = pos;// -vec2(render_bounds->pos);
		menu->self_open(user_ui);
	}

	focus();
	return true;
}

void GUI::Elements::FlowGraph::Canvas::on_key_action(KeyAction action, KeyCode key, KeyMods mods)
{
	if (action != KeyAction::Down) return;
	if (key == KeyCode::Delete)
	{
		auto copy = linking;

		for (auto& p : copy)
		{
			if (p->selected)
				p->from->p->unlink(p->to->p->get_ptr());
		}

		auto nc = nodes;

		for (auto& p : nc)
		{
			if (p.second->selected)
				p.first->remove();
		}
	}

	if (key == KeyCode::Space)
	{
		g->auto_layout();
		for (auto& [node, win] : nodes)
			win->pos = node->pos;
		graph_in->pos  = g->pos_in;
		graph_out->pos = g->pos_out;
	}
}

bool GUI::Elements::FlowGraph::Canvas::on_wheel(MouseWheel type, float value, vec2 pos)
{
	scale_speed += value * 0.1f;
	wheel_pos = pos;
	return true;
}

void GUI::Elements::FlowGraph::Canvas::think(float dt)
{
	if (abs(scale_speed) > 0.03f)
	{
		float pscale = contents->scale;
		scale_speed *= std::exp(-20 * dt);
		contents->scale *= 1 + scale_speed / 10.0f;
		contents->scale = math::clamp(contents->scale, 0.1f, 1.0f);
		pscale = contents->scale / pscale;
		vec2 mp = wheel_pos - get_render_bounds().pos;
		contents->pos = pscale * (contents->pos.get() - mp) + mp;
	}
}
void GUI::Elements::FlowGraph::Canvas::on_add(Base* parent)
{
	ScrollContainer::on_add(parent);

	// Not init(): at that point (see manager::add_graph) this canvas hasn't
	// been wrapped in a tab_button or attached to a TabControl yet, so a
	// handler couldn't find where it actually landed. on_add() fires once
	// it's really in the tree -- e.g. main.cpp's settings-panel hook looks
	// up this graph's own tab_button (via main_manager) to find its real
	// owning TabControl, rather than targeting some hardcoded dock.
	if (on_open)
		on_open(this);
}

GUI::Elements::FlowGraph::Canvas::Canvas(Manager* main_manager)
{
	this->main_manager = main_manager;
	allow_overflow = true;
	docking = Dock::Fill;
	contents->size = { 120, 120 };
	contents->clip_child = false;
	contents->scale = 1;
	contents->map_to_pixels = false;
	contents->height_size = SizeType::Fixed;
	contents->width_size = SizeType::Fixed;
	contents->docking = Dock::None;
	selection.reset(new Base());
	selection->draw_helper = true;
	selection->visible = false;
	selection->clickable = false;
	contents->add_child(selection);
	comments.reset(new Base());
	comments->clamp_to_parent = ParentClamp::None;
	comments->clickable = false;
	comments->clip_child = false;
	comments->docking = Dock::Fill;
	contents->add_child(comments);

	toolbar.reset(new ToolbarPanel());
	toolbar->docking = Dock::None;
	toolbar->pos = vec2(8, 8);
	toolbar->height_size = SizeType::MatchChildren;
	toolbar->width_size = SizeType::MatchChildren;
	toolbar->padding = { 4, 4, 4, 4 };

	auto rearrange_btn = std::make_shared<Button>();
	rearrange_btn->get_label()->text = "Rearrange";
	rearrange_btn->docking = Dock::Top;
	rearrange_btn->size = { 100, 26 };
	rearrange_btn->on_click = [this](Button::ptr)
	{
		g->auto_layout();
		for (auto& [node, win] : nodes)
			win->pos = node->pos;
		graph_in->pos  = g->pos_in;
		graph_out->pos = g->pos_out;
	};
	toolbar->add_child(rearrange_btn);
	Base::add_child(toolbar);
}

bool GUI::Elements::FlowGraph::Canvas::on_mouse_move(vec2 pos)
{
	if (selection->visible)
	{
		vec2 cur_pos = (pos - vec2(contents->get_render_bounds().pos)) / contents->scale;
		selection->pos = vec2::min(cur_pos, select_pos);
		selection->size = vec2::max(cur_pos, select_pos) - vec2::min(cur_pos, select_pos);

		if (selection->size->x > 5 && selection->size->y > 5)
			on_select();
	}

	return true;
}

void GUI::Elements::FlowGraph::Canvas::on_select(ComponentWindow* w)
{
	for (auto n : nodes)
		n.second->selected = n.second.get() == w;

	for (auto n : linking)
		n->selected = false;

	graph_in->selected = graph_in.get() == w;
	graph_out->selected = graph_out.get() == w;
}

void GUI::Elements::FlowGraph::Canvas::on_select()
{
	for (auto n : nodes)
		n.second->selected = n.second->test(selection->pos.get(), selection->pos.get() + selection->size.get());

	for (auto l : linking)
		l->selected = l->test(selection->get_render_bounds().pos, vec2(selection->get_render_bounds().pos) + vec2(selection->get_render_bounds().size));

	graph_in->selected = graph_in->test(selection->pos.get(), selection->pos.get() + selection->size.get());
	graph_out->selected = graph_out->test(selection->pos.get(), selection->pos.get() + selection->size.get());
}

bool GUI::Elements::FlowGraph::Canvas::can_accept(DragNDropPackage::ptr p)
{
	auto item = p->element.lock()->get_ptr<GUI::Elements::AssetItem>();
	return !!item;
}

bool GUI::Elements::FlowGraph::Canvas::on_drop(DragNDropPackage::ptr p, vec2 pos)
{
	auto item = p->element.lock()->get_ptr<GUI::Elements::AssetItem>();
	my_variant v;
	v = item;

	if (item)
	{
		auto res = g->on_drop(v);

		vec2 t = (pos - vec2(contents->get_render_bounds().pos)) / contents->scale;

		for (auto& e : res)
			e->pos = t;
	}
	return true;
}

void GUI::Elements::FlowGraph::Canvas::on_move(Comment* w, vec2 dt)
{
	vec2 old_pos = w->pos.get() - dt;
	auto f = [w, old_pos, dt](Base::ptr n)
	{
		{
			n->pos = n->pos.get() + dt;
		}
	};

	for (auto n : w->inner_components)
		f(n);
}

void GUI::Elements::FlowGraph::Canvas::on_move(ComponentWindow* w, vec2 dt)
{
	auto f = [w, dt](ComponentWindow::ptr n)
	{
		if (n->selected && n.get() != w)
			n->pos = n->pos.get() + dt;
	};

	for (auto n : nodes)
		f(n.second);

	f(graph_in);
	f(graph_out);
}

void GUI::Elements::FlowGraph::Canvas::on_start_drag(Comment* w)
{
	std::vector<Base::ptr> res;
	auto f = [w, &res](ComponentWindow::ptr n)
	{
		if (n->test_full(w->pos.get(), w->pos.get() + w->size.get()))
			res.push_back(n);
	};
	auto f2 = [w, &res](Comment::ptr n)
	{
		if (n.get() != w && n->test_full(w->pos.get(), w->pos.get() + w->size.get()))
			res.push_back(n);
	};

	for (auto n : windows)
		f2(n.second);

	for (auto n : nodes)
		f(n.second);

	f(graph_in);
	f(graph_out);
	w->inner_components = res;
}

void GUI::Elements::FlowGraph::Canvas::init(::FlowGraph::Graph* g)
{
	this->g = g;
	g->add_listener(this, true);
	contents->pos = g->cam_pos;

	g->auto_layout();
	for (auto& [node, win] : nodes)
		win->pos = node->pos;
	if (graph_in)  graph_in->pos  = g->pos_in;
	if (graph_out) graph_out->pos = g->pos_out;
}

GUI::Elements::FlowGraph::Canvas::~Canvas()
{
	if (g && on_close)
		on_close(this);
}

bool GUI::Elements::FlowGraph::LinkItem::need_drag_drop()
{
	return dynamic_cast<::FlowGraph::Output*>(p) || dynamic_cast<::FlowGraph::GraphInput*>(p);
}

bool GUI::Elements::FlowGraph::LinkItem::can_accept(DragNDropPackage::ptr e)
{
	if (e->name != "link_item")
		return false;

	auto l = e->element.lock()->get_ptr<LinkItem>();
	return p->can_link(l->p);
}

bool GUI::Elements::FlowGraph::LinkItem::on_drop(DragNDropPackage::ptr e, vec2)
{
	auto l = e->element.lock()->get_ptr<LinkItem>();
	l->p->link(p->get_ptr());
	return true;
}

void GUI::Elements::FlowGraph::LinkItem::on_dragdrop_start(DragNDropPackage::ptr e)
{
	if (!beaming && can_accept(e))
	{
		beaming = true;
		beam_time = 0;
	}
}

void GUI::Elements::FlowGraph::LinkItem::on_dragdrop_end()
{
	beaming = false;
}

bool GUI::Elements::FlowGraph::LinkItem::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
{
	if (can_delete && button == MouseButton::Right)
	{
		if (action == MouseAction::Up)
		{
			MenuList::ptr menu(new MenuList());
			menu->add_item("remove")->on_click = [this](MenuListElement::ptr e)
			{
				p->remove();
			};
			menu->pos = pos;// -vec2(render_bounds->pos);
			menu->self_open(user_ui);
		}

		return true;
	}

	if (button == MouseButton::Left || action == MouseAction::Up)
	{
		auto l = line.lock();

		if (l)      l->draw_helper = true;
		FlowGraph::Manager::get().on_edit(get_ptr<LinkItem>());
	}

	return true;
}
