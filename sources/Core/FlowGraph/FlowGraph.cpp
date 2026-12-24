module Core:FlowGraph;

import :Data;
import :Hash;
import :Utils;
import :Serialization;
import :Math;

namespace FlowGraph
{
	void Graph::remove_node(std::shared_ptr<Window> node)
	{
		node->on_remove();

		if (node->get_ptr<Node>())
			nodes.erase(node->get_ptr<Node>());
		else
			windows.erase(node);
	}

	void Graph::clear()
	{
		for (auto window : windows)
			window->on_remove();

		for (auto node : nodes)
			node->on_remove();

		nodes.clear();
		windows.clear();
	}

	Graph::Graph()
	{
	}

	Graph::~Graph()
	{
		connections.clear();
		nodes.clear();
	}

	void Graph::reset_for()
	{
		Node::reset_for();

		for (auto n : nodes)
			n->reset_for();

		output_count = 0;
		connected_outputs = 0;

		for (auto o : output_parametres)
			connected_outputs += o->input_connections.size();
	}

	void Graph::start(GraphContext* context)
	{
		this->context = context;
		reset_for();

		if (start_child_nodes)
			for (auto n : nodes)
			{
				Graph* g = dynamic_cast<Graph*>(n.get());

				if (g)
					g->start(context);
				else
				{
					if (!n->has_inputs())
						context->add_task(n.get());
				}
			}

		if (!owner)
		{
			(*this)(context);

			if (connected_outputs == 0)
				on_finish();
		}
	}

	void Graph::set_start_if_output_recursive(bool v)
	{
		for (auto n : nodes)
		{
			n->start_if_output = v;

			if (Graph* g = dynamic_cast<Graph*>(n.get()))
				g->set_start_if_output_recursive(v);
		}
	}

	void Graph::register_node(std::shared_ptr<Window> node)
	{
		if (node->owner && node->owner != this)
			node->remove();

		node->on_add(this);

		if (node->get_ptr<Node>())
			nodes.insert(node->get_ptr<Node>());
		else
			windows.insert(node);

		for (auto listener : listeners)
			node->add_listener(listener, true);
	}

	Node::~Node()
	{
		shutdown();
	}

	void Node::reset_for()
	{
		received_inputs = 0;

		for (auto p : input_parametres)
			p->clear();

		for (auto p : output_parametres)
			p->clear();
	}

	void Node::shutdown()
	{
		for (auto&& e : input_parametres)
			e->shutdown();

		for (auto&& e : output_parametres)
			e->shutdown();
	}

	bool Node::test_start()
	{
		if (start_if_output)
		{
			bool start = false;

			for (auto& p : output_parametres)
			{
				if (p->enabled && p->output_connections.size())
					start = true;
			}

			if (!start) return false;
		}

		auto res = received_inputs == input_parametres.size();

		if (owner && res)
		{
			received_inputs = 0;
			owner->add_task(this);
		}

		return res;
	}

	void Node::on_input(Input* i)
	{
		received_inputs++;
		test_start();
	}

	void Node::on_output(Output* i)
	{
	}

	void Window::on_add(Graph* g)
	{
		this->owner = g;
	}

	void Node::on_remove()
	{
		for (auto o : output_parametres)
			o->unlink_output();

		for (auto i : input_parametres)
			i->unlink_input();

		Window::on_remove();
	}

	void Window::remove()
	{
		owner->remove_node(get_ptr());
	}

	void Window::on_remove()
	{
		for (auto listener : listeners)
			listener->on_remove(this);

		owner = nullptr;
	}

	void Node::on_done(GraphContext*)
	{
		for (auto c : output_parametres)
		{
			if (!c->immediate_send_next)
				c->send_next();
		}
	}

	void Node::on_start(GraphContext*)
	{
	}

	void Window::on_tell(GraphListener* listener)
	{
		listener->on_register(this);
	}

	void Node::on_tell(GraphListener* listener)
	{
		Window::on_tell(listener);

		for (auto& i : input_parametres)
			listener->on_add_input(i.get());

		for (auto& p : output_parametres)
			listener->on_add_output(p.get());
	}

	void Node::remove_input(Input::ptr i)
	{
		i->unlink_input();
		i->unlink_output();
		input_parametres.erase(std::remove(input_parametres.begin(), input_parametres.end(), i), input_parametres.end());

		for (auto listener : listeners)
			listener->on_remove_input(i.get());
	}

	void Node::remove_output(Output::ptr o)
	{
		o->unlink_input();
		o->unlink_output();
		output_parametres.erase(std::remove(output_parametres.begin(), output_parametres.end(), o), output_parametres.end());

		for (auto listener : listeners)
			listener->on_remove_output(o.get());
	}

	Input::ptr Node::get_input(int i)
	{
		return input_parametres[i];
	}

	Output::ptr Node::get_output(int i)
	{
		return output_parametres[i];
	}

	void Graph::operator()(GraphContext* graph)
	{
		context = graph;

		for (auto& n : nodes)
			n->test_start();

		for (auto i : input_parametres)
			i->send_next();
	}

	void Graph::on_output(Output* i)
	{
		output_count++;

		if (output_count == output_parametres.size())
			on_finish();
	}

	void Graph::on_finish()
	{
	}

	void Graph::add_task(Node* node)
	{
		context->add_task(node);
	}

	std::list<Node::ptr> Graph::on_drop(my_variant value)
	{
		return {};
	}

	void Graph::add_listener(GraphListener* listener, bool tell_all)
	{
		for (auto& n : nodes)
			n->add_listener(listener, tell_all);

		for (auto& n : windows)
			n->add_listener(listener, tell_all);

		Node::add_listener(listener, tell_all);

		for (auto& n : connections)
			n->add_listener(listener, tell_all);
	}

	bool Parameter::link(Parameter::ptr i)
	{
		if (!i->can_link(this))
			return false;

		Connection::ptr c(new Connection());

		auto ptr = get_ptr<Parameter>();
		c->register_connection(owner->get_graph(), ptr, i);

		for (auto listener : owner->listeners)
			c->add_listener(listener);

		return true;
	}

	bool Parameter::unlink(Parameter::ptr i)
	{
		auto t = get_ptr<Parameter>();
		auto it = std::find_if(output_connections.begin(), output_connections.end(), [t, i](const Connection::ptr& c)
			{
				return c->from == t && c->to == i;
			});

		if (it != output_connections.end())
			(*it)->unlink();

		return true;
	}

	Output::~Output()
	{
	}

	void Output::on_put()
	{
		Parameter::on_put();
		owner->on_output(this);
	}

	void Output::remove()
	{
		owner->remove_output(get_ptr<Output>());
	}

	void Input::on_put()
	{
		Parameter::on_put();
		owner->on_input(this);
	}

	void Input::remove()
	{
		owner->remove_input(get_ptr<Input>());
	}

	bool GraphInput::link(Parameter::ptr i)
	{
		if (!i->can_link(this))
			return false;

		Connection::ptr c(new Connection());

		auto ptr = get_ptr<Parameter>();
		c->register_connection(dynamic_cast<Graph*>(owner), ptr, i);

		for (auto listener : owner->get_listeners())
			c->add_listener(listener);

		return true;
	}

	bool GraphInput::can_link(Parameter* o)
	{
		if (!Parameter::can_link(o))
			return false;

		Output* p = dynamic_cast<Output*>(o);

		if (p)
		{
			if (p->owner->get_graph() == dynamic_cast<Graph*>(owner))
				return false;

			if (owner->get_graph() == dynamic_cast<Graph*>(o->owner))
				return false;
		}

		return true;
	}

	void Parameter::unlink_input()
	{
		std::set<std::shared_ptr<Connection>> i_c = input_connections;

		for (auto c : i_c)
			c->unlink();
	}

	void Parameter::unlink_output()
	{
		std::set<std::shared_ptr<Connection>> o_c = output_connections;

		for (auto c : o_c)
			c->unlink();
	}

	void Parameter::set_enabled(bool value, bool force)
	{
		if (!value)
		{
			enabled = false;

			for (auto& o : output_connections)
				if (o->enabled)
				{
					enabled = true;
					break;
				}
		}
		else
			enabled = value;

		for (auto& i : input_connections)
			i->set_enabled(value || enabled);
	}

	void Parameter::on_put()
	{
		if (immediate_send_next)
			send_next();
	}

	void Parameter::send_next()
	{
		if (value.exists())
			for (auto c : output_connections)
				c->pass(value);

		if (can_output)
			value = nullptr;
	}

	bool Parameter::can_link(Parameter* p)
	{
		if (!can_input) return false;

		if (!p->can_output) return false;

		if (p->owner == owner)
			return false;

		if (!type->can_cast(p->type.get()))
			return false;

		if (only_one_input)
			return input_connections.empty();

		return true;
	}

	void Connection::register_connection(Graph* g, Parameter::ptr& from, Parameter::ptr& to)
	{
		this->from = from;
		this->to = to;
		auto t = get_ptr();
		from->output_connections.insert(t);
		to->input_connections.insert(t);
		g->connections.insert(get_ptr());
		this->g = g;
		tell();
	}

	void Connection::register_connection(Graph* g)
	{
		auto t = get_ptr();
		from->output_connections.insert(t);
		to->input_connections.insert(t);
		this->g = g;
		tell();
	}

	void Connection::on_tell(GraphListener* listener)
	{
		listener->on_link(from.get(), to.get());
	}

	void Connection::set_enabled(bool value)
	{
		enabled = value;
		from->set_enabled(enabled, false);
	}

	void Connection::unlink()
	{
		auto t = get_ptr();
		from->output_connections.erase(t);
		to->input_connections.erase(t);

		for (auto listener : listeners)
			listener->on_unlink(from.get(), to.get());

		if (g)
			g->connections.erase(get_ptr());
	}

	bool GraphOutput::can_link(Parameter* o)
	{
		if (!Parameter::can_link(o))
			return false;

		Output* p = dynamic_cast<Output*>(o);

		if (!p) return false;

		return p->owner->get_graph() == dynamic_cast<Graph*>(owner);
	}

	GraphListener::~GraphListener()
	{
		auto c = owners;

		for (auto o : c)
			o->remove_listener(this);
	}

	void GraphContext::run(Node* node)
	{
		(*node)(this);
	}

	Graph* GraphContext::create_graph()
	{
		return new Graph();
	}

	void GraphContext::add_task(Node* node)
	{
		run(node);
	}

	void Graph::auto_layout()
	{
		// ── 1. Index nodes ────────────────────────────────────────────────────
		std::vector<Node*> verts;
		std::map<Node*, int> idx;
		for (auto& n : nodes)
		{
			idx[n.get()] = (int)verts.size();
			verts.push_back(n.get());
		}
		const int N = (int)verts.size();
		if (N == 0) return;

		// ── 2. Build adjacency lists ──────────────────────────────────────────
		std::vector<std::vector<int>> succ(N), pred(N);
		struct Edge { int from, to; bool back = false; Connection::ptr conn; };
		std::vector<Edge> edges;

		for (int u = 0; u < N; ++u)
			for (auto& p : verts[u]->output_parametres)
				for (auto& c : p->output_connections)
				{
					auto it = idx.find(c->to->owner);
					if (it == idx.end()) continue;
					int v = it->second;
					edges.push_back({u, v, false, c});
					succ[u].push_back((int)edges.size() - 1);
					pred[v].push_back((int)edges.size() - 1);
				}

		// ── 3. Back-edge detection (DFS) ─────────────────────────────────────
		enum class S : uint8_t { Unvisited, OnStack, Done };
		std::vector<S> state(N, S::Unvisited);
		std::function<void(int)> dfs = [&](int u)
		{
			state[u] = S::OnStack;
			for (int ei : succ[u])
			{
				auto& e = edges[ei];
				if      (state[e.to] == S::OnStack) e.back = true;
				else if (state[e.to] == S::Unvisited) dfs(e.to);
			}
			state[u] = S::Done;
		};
		for (int i = 0; i < N; ++i)
			if (state[i] == S::Unvisited) dfs(i);

		// ── 4. Layer assignment (Kahn BFS, longest path) ──────────────────────
		std::vector<int> layer(N, 0), in_deg(N, 0);
		for (auto& e : edges)
			if (!e.back) in_deg[e.to]++;

		std::queue<int> q;
		for (int i = 0; i < N; ++i)
			if (in_deg[i] == 0) q.push(i);

		while (!q.empty())
		{
			int u = q.front(); q.pop();
			for (int ei : succ[u])
			{
				auto& e = edges[ei];
				if (e.back) continue;
				layer[e.to] = std::max(layer[e.to], layer[u] + 1);
				if (--in_deg[e.to] == 0) q.push(e.to);
			}
		}

		const int max_layer = *std::max_element(layer.begin(), layer.end());

		// ── 5. Group by layer, assign initial rank ────────────────────────────
		std::vector<std::vector<int>> layers(max_layer + 1);
		for (int i = 0; i < N; ++i)
			layers[layer[i]].push_back(i);

		std::vector<int> rank(N, 0);
		for (auto& lyr : layers)
			for (int r = 0; r < (int)lyr.size(); ++r)
				rank[lyr[r]] = r;

		// ── 6. Crossing minimisation (2 sweeps, port-aware barycenter) ──────────
		// Port fraction: offset within [0,1) for which port of the neighbour
		// node is connected, so two nodes linking different ports of the same
		// neighbour get different barycenters and can be correctly ordered.
		auto port_frac = [](Parameter* p, bool use_inputs) -> float
		{
			auto* owner = p->owner;
			if (use_inputs)
			{
				auto& v = owner->input_parametres;
				int total = (int)v.size();
				if (total <= 1) return 0.0f;
				for (int i = 0; i < total; ++i)
					if (v[i].get() == p) return (float)i / total;
			}
			else
			{
				auto& v = owner->output_parametres;
				int total = (int)v.size();
				if (total <= 1) return 0.0f;
				for (int i = 0; i < total; ++i)
					if (v[i].get() == p) return (float)i / total;
			}
			return 0.0f;
		};

		auto barycenter = [&](int u, int neighbour_layer) -> float
		{
			float sum = 0; int cnt = 0;
			for (int ei : succ[u])
			{
				auto& e = edges[ei];
				if (!e.back && layer[e.to] == neighbour_layer)
				{
					float pf = e.conn ? port_frac(e.conn->to.get(), true) : 0.0f;
					sum += rank[e.to] + pf;
					++cnt;
				}
			}
			for (int ei : pred[u])
			{
				auto& e = edges[ei];
				if (!e.back && layer[e.from] == neighbour_layer)
				{
					float pf = e.conn ? port_frac(e.conn->from.get(), false) : 0.0f;
					sum += rank[e.from] + pf;
					++cnt;
				}
			}
			return cnt ? sum / cnt : (float)rank[u];
		};

		for (int sweep = 0; sweep < 2; ++sweep)
		{
			for (int l = 1; l <= max_layer; ++l)
			{
				std::stable_sort(layers[l].begin(), layers[l].end(),
					[&](int a, int b){ return barycenter(a, l-1) < barycenter(b, l-1); });
				for (int r = 0; r < (int)layers[l].size(); ++r)
					rank[layers[l][r]] = r;
			}
			for (int l = max_layer - 1; l >= 0; --l)
			{
				std::stable_sort(layers[l].begin(), layers[l].end(),
					[&](int a, int b){ return barycenter(a, l+1) < barycenter(b, l+1); });
				for (int r = 0; r < (int)layers[l].size(); ++r)
					rank[layers[l][r]] = r;
			}
		}

		// ── 7. Coordinate assignment ──────────────────────────────────────────
		constexpr float x_spacing = 350.0f;
		constexpr float y_spacing = 150.0f;

		for (int i = 0; i < N; ++i)
			verts[i]->pos = vec2(layer[i] * x_spacing, rank[i] * y_spacing);

		// Y relaxation — nudge each node toward average neighbour y, preserving rank order
		for (int iter = 0; iter < 3; ++iter)
		{
			std::vector<float> new_y(N);
			for (int u = 0; u < N; ++u)
			{
				float sum = 0; int cnt = 0;
				for (int ei : succ[u]) { if (!edges[ei].back) { sum += verts[edges[ei].to  ]->pos.y; ++cnt; } }
				for (int ei : pred[u]) { if (!edges[ei].back) { sum += verts[edges[ei].from]->pos.y; ++cnt; } }
				new_y[u] = cnt ? sum / cnt : verts[u]->pos.y;
			}
			for (auto& lyr : layers)
			{
				for (int r = 0; r < (int)lyr.size(); ++r)
				{
					int u = lyr[r];
					float lo = r > 0                    ? verts[lyr[r-1]]->pos.y + y_spacing * 0.5f : -1e9f;
					float hi = r < (int)lyr.size() - 1 ? verts[lyr[r+1]]->pos.y - y_spacing * 0.5f :  1e9f;
					verts[u]->pos = vec2(verts[u]->pos.x, std::clamp(new_y[u], lo, hi));
				}
			}
		}

		// Position graph_in: layer -1, vertically centred on the nodes it feeds
		{
			float sum = 0; int cnt = 0;
			for (auto& p : input_parametres)
				for (auto& c : p->output_connections)
				{
					auto it = idx.find(c->to->owner);
					if (it != idx.end()) { sum += verts[it->second]->pos.y; ++cnt; }
				}
			pos_in = vec2(-x_spacing, cnt ? sum / cnt : 0.0f);
		}

		// Position graph_out: layer max+1, vertically centred on the nodes feeding it
		{
			float sum = 0; int cnt = 0;
			for (auto& p : output_parametres)
				for (auto& c : p->input_connections)
				{
					auto it = idx.find(c->from->owner);
					if (it != idx.end()) { sum += verts[it->second]->pos.y; ++cnt; }
				}
			pos_out = vec2((max_layer + 1) * x_spacing, cnt ? sum / cnt : 0.0f);
		}
	}

	void Graph::place_node(Node* n)
	{
		constexpr float x_spacing = 350.0f;
		constexpr float y_spacing = 150.0f;

		// Layer = one past the deepest predecessor
		int node_layer = 0;
		for (auto& p : n->input_parametres)
			for (auto& c : p->input_connections)
			{
				auto* pred = c->from->owner;
				if (pred == this) continue;
				int pred_layer = (int)std::round(pred->pos.x / x_spacing);
				node_layer = std::max(node_layer, pred_layer + 1);
			}

		// Count siblings already at this layer
		int count = 0;
		for (auto& other : nodes)
		{
			if (other.get() == n) continue;
			if ((int)std::round(other->pos.x / x_spacing) == node_layer)
				++count;
		}

		n->pos = { node_layer * x_spacing, count * y_spacing };
	}

	// ---- listenable -------------------------------------------------------------

	void Listenable::tell()
	{
		for (auto listener : listeners)
			on_tell(listener);
	}

	std::set<GraphListener*> Listenable::get_listeners()
	{
		return listeners;
	}

	void Listenable::add_listener(GraphListener* listener, bool send_all)
	{
		if (!listener)
			return;

		listeners.insert(listener);
		listener->owners.insert(this);

		if (send_all)
			on_tell(listener);
	}

	void Listenable::remove_listener(GraphListener* listener)
	{
		listeners.erase(listener);
		listener->owners.erase(this);
	}

	Listenable::~Listenable()
	{
		auto c = listeners;

		for (auto listener : c)
			remove_listener(listener);
	}

	// ---- strict_parameter -------------------------------------------------------

	bool StrictParameter::can_cast(ParameterType* /*other*/)
	{
		return true;
	}

	// ---- parameter --------------------------------------------------------------

	void Parameter::shutdown()
	{
		input_connections.clear();
		output_connections.clear();
	}

	void Parameter::clear()
	{
		value.clear();
	}

	bool Parameter::has_value()
	{
		return value.exists();
	}

	bool Parameter::has_default()
	{
		return default_value.exists();
	}

	bool Parameter::has_input()
	{
		return !input_connections.empty();
	}

	// ---- connection -------------------------------------------------------------

	void Connection::pass(my_variant value)
	{
		if (enabled)
			to->put(value);
	}

	Connection::~Connection()
	{
		from = nullptr;
		to = nullptr;
	}

	// ---- input ------------------------------------------------------------------

	Input::Input(Node* owner)
	{
		this->owner = owner;
		can_input = true;
	}

	Input::Input()
	{
	}

	// ---- output -----------------------------------------------------------------

	Output::Output(Node* owner)
	{
		this->owner = owner;
		can_output = true;
	}

	Output::Output()
	{
	}

	// ---- Node -------------------------------------------------------------------

	unsigned int Node::get_id()
	{
		return "undefined"_crc32;
	}

	unsigned int Node::get_graph_id()
	{
		return "undefined"_crc32;
	}

	// ---- graph_input ------------------------------------------------------------

	GraphInput::GraphInput()
	{
		immediate_send_next = false;
		can_output = true;
	}

	GraphInput::GraphInput(Node* n) : Input(n)
	{
		immediate_send_next = false;
		can_output = true;
	}

	// ---- graph_output -----------------------------------------------------------

	GraphOutput::GraphOutput()
	{
		immediate_send_next = false;
		can_input = true;
	}

	GraphOutput::GraphOutput(Node* n) : Output(n)
	{
		immediate_send_next = false;
		can_input = true;
	}
} // namespace FlowGraph

SERIALIZE_IMPL(FlowGraph::ParameterType) {}

SERIALIZE_IMPL(FlowGraph::StrictParameter)
{
	SAVE_PARENT(ParameterType);
}

SERIALIZE_IMPL(FlowGraph::Parameter)
{
	ar& NVP(type);
	ar& NVP(name);
	ar& NVP(only_one_input);
	ar& NVP(can_input);
	ar& NVP(can_output);
}

SERIALIZE_IMPL(FlowGraph::Connection)
{
	ar& NVP(from);
	ar& NVP(to);
}

SERIALIZE_IMPL(FlowGraph::Input)
{
	SAVE_PARENT(Parameter);
}

SERIALIZE_IMPL(FlowGraph::Output)
{
	SAVE_PARENT(Parameter);
}

SERIALIZE_IMPL(FlowGraph::Window)
{
	ar& NVP(name);
	ar& NVP(pos);
	ar& NVP(size);
}

SERIALIZE_IMPL(FlowGraph::Node)
{
	SAVE_PARENT(Window);

	ar& NVP(input_parametres);
	ar& NVP(output_parametres);

	for (auto n : input_parametres)
		n->owner = this;

	for (auto n : output_parametres)
		n->owner = this;
}

SERIALIZE_IMPL(FlowGraph::GraphInput)
{
	SAVE_PARENT(Input);
}

SERIALIZE_IMPL(FlowGraph::GraphOutput)
{
	SAVE_PARENT(Output);
}

SERIALIZE_IMPL(FlowGraph::Graph)
{
	SAVE_PARENT(Node);
	ar& NVP(nodes);
	ar& NVP(cam_pos);
	ar& NVP(windows);
	ar& NVP(pos_in);
	ar& NVP(pos_out);

	for (auto n : nodes)
		n->owner = this;

	for (auto n : windows)
		n->owner = this;

	ar& NVP(connections);

	IF_LOAD()
	{
		for (auto& c : connections)
			c->register_connection(this);
	}
}

REGISTER_TYPE_AS(FlowGraph::Window, "FlowGraph::window");
REGISTER_TYPE(FlowGraph::Node);
REGISTER_TYPE_AS(FlowGraph::Input, "FlowGraph::input");
REGISTER_TYPE_AS(FlowGraph::Output, "FlowGraph::output");
REGISTER_TYPE_AS(FlowGraph::Graph, "FlowGraph::graph");
REGISTER_TYPE_AS(FlowGraph::GraphInput, "FlowGraph::graph_input");
REGISTER_TYPE_AS(FlowGraph::GraphOutput, "FlowGraph::graph_output");
REGISTER_TYPE_AS(FlowGraph::ParameterType, "FlowGraph::parameter_type");
REGISTER_TYPE_AS(FlowGraph::StrictParameter, "FlowGraph::strict_parameter");
CEREAL_FORCE_REGISTER(FlowGraph::Window);
// FlowGraph::Node is abstract (pure virtual operator()) — no CEREAL_FORCE_REGISTER
CEREAL_FORCE_REGISTER(FlowGraph::Input);
CEREAL_FORCE_REGISTER(FlowGraph::Output);
CEREAL_FORCE_REGISTER(FlowGraph::Graph);
CEREAL_FORCE_REGISTER(FlowGraph::GraphInput);
CEREAL_FORCE_REGISTER(FlowGraph::GraphOutput);
// FlowGraph::ParameterType is abstract (pure virtual can_cast) — no CEREAL_FORCE_REGISTER
CEREAL_FORCE_REGISTER(FlowGraph::StrictParameter);

// Polymorphic cast paths — registered shallower-first so the BFS builds
// transitive paths (e.g. parameter→graph_input) in a single pass.
CEREAL_REGISTER_POLYMORPHIC_RELATION(FlowGraph::Window,         FlowGraph::Node);
CEREAL_REGISTER_POLYMORPHIC_RELATION(FlowGraph::Node,           FlowGraph::Graph);
CEREAL_REGISTER_POLYMORPHIC_RELATION(FlowGraph::Parameter,      FlowGraph::Input);
CEREAL_REGISTER_POLYMORPHIC_RELATION(FlowGraph::Parameter,      FlowGraph::Output);
CEREAL_REGISTER_POLYMORPHIC_RELATION(FlowGraph::Input,          FlowGraph::GraphInput);
CEREAL_REGISTER_POLYMORPHIC_RELATION(FlowGraph::Output,         FlowGraph::GraphOutput);
CEREAL_REGISTER_POLYMORPHIC_RELATION(FlowGraph::ParameterType, FlowGraph::StrictParameter);

CEREAL_FORCE_REGISTER_RELATION(FlowGraph::Window,         FlowGraph::Node);
CEREAL_FORCE_REGISTER_RELATION(FlowGraph::Node,           FlowGraph::Graph);
CEREAL_FORCE_REGISTER_RELATION(FlowGraph::Parameter,      FlowGraph::Input);
CEREAL_FORCE_REGISTER_RELATION(FlowGraph::Parameter,      FlowGraph::Output);
CEREAL_FORCE_REGISTER_RELATION(FlowGraph::Input,          FlowGraph::GraphInput);
CEREAL_FORCE_REGISTER_RELATION(FlowGraph::Output,         FlowGraph::GraphOutput);
CEREAL_FORCE_REGISTER_RELATION(FlowGraph::ParameterType, FlowGraph::StrictParameter);
