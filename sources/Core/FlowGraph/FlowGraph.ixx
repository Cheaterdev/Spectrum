export module Core:FlowGraph;

import :Data;
import :Utils;
import :Serialization;
import :Math;

export
{
	namespace FlowGraph
	{
		struct Parameter;

		class Input;
		class Output;
		class Graph;
		class Node;
		class Window;
		class GraphContext;

		class Connection;

		class Listenable;

		class GraphListener
		{
			friend class Listenable;
			std::set<Listenable*> owners;
		protected:
			virtual ~GraphListener();

		public:
			virtual void on_register(Window*) = 0;
			virtual void on_remove(Window*) = 0;

			virtual void on_add_input(Parameter*) = 0;
			virtual void on_remove_input(Parameter*) = 0;

			virtual void on_add_output(Parameter*) = 0;
			virtual void on_remove_output(Parameter*) = 0;

			virtual void on_link(Parameter*, Parameter*) = 0;
			virtual void on_unlink(Parameter*, Parameter*) = 0;
		};

		class Listenable
		{
		protected:
			std::set<GraphListener*> listeners;
			virtual void on_tell(GraphListener* listener) = 0;
			void tell();

		public:
			std::set<GraphListener*> get_listeners();
			virtual void add_listener(GraphListener* listener, bool send_all = true);
			virtual void remove_listener(GraphListener* listener);
			virtual ~Listenable();
		};

		struct ParameterType
		{
			virtual bool can_cast(ParameterType* other) = 0;
			virtual ~ParameterType() = default;
		private:
			SERIALIZE_DECL();
		};

		struct StrictParameter : public ParameterType
		{
			virtual bool can_cast(ParameterType* other) override;
			virtual ~StrictParameter() = default;
		private:
			SERIALIZE_DECL();
		};

		template<class T>
		concept ClassParameterType = std::is_base_of<ParameterType, T>::value;

		struct Parameter : public shared_object<Parameter>
		{
			my_variant value;
			my_variant default_value;

			std::unique_ptr<ParameterType> type;
			std::string name;
			bool only_one_input = true;
			bool can_input = false;
			bool can_output = false;
			bool enabled = true;
			void shutdown();
			void clear();

			using ptr = std::shared_ptr<Parameter>;

			virtual ~Parameter() {}

			void set_enabled(bool value, bool force = true);

			virtual void on_put();

			template<class T>
			void put(T value)
			{
				if (this->value.exists())
					return;

				this->value = value;
				on_put();
			}

			template<class T>
			void reset(T value)
			{
				this->value = value;
			}

			template<class T>
			T get()
			{
				if (value.exists())
					return value.get<T>();

				return default_value.get<T>();
			}

			bool has_value();

			// False when get<T>() has nothing to fall back on: left unlinked, the
			// parameter gives an empty value rather than a deliberate default.
			bool has_default();
			Node* owner;

			std::set<std::shared_ptr<Connection>> input_connections;
			std::set<std::shared_ptr<Connection>> output_connections;
			virtual bool link(Parameter::ptr i);
			virtual bool unlink(Parameter::ptr i);

			virtual bool can_link(Parameter*);

			virtual void remove()
			{
			}

			bool has_input();

		public:
			bool immediate_send_next = true;
			virtual void send_next();

		private:
			friend class Graph;
			friend class Output;
			friend class Input;
			friend class Connection;
			friend class Node;

			void unlink_input();
			void unlink_output();

			SERIALIZE_DECL();
		};

		class Connection : public shared_object<Connection>, public Listenable
		{
			Graph* g = nullptr;
		public:
			Parameter::ptr from;
			Parameter::ptr to;
			bool enabled = true;
			using ptr = std::shared_ptr<Connection>;

			void register_connection(Graph* g, Parameter::ptr& from, Parameter::ptr& to);
			void register_connection(Graph* g);

			void pass(my_variant value);

			void set_enabled(bool value);
			void unlink();

			virtual void on_tell(GraphListener* listener) override;
			~Connection();

		private:
			SERIALIZE_DECL();
		};

		class Input : public Parameter
		{
		public:
			using ptr = std::shared_ptr<Input>;
			virtual ~Input() = default;
		private:
			friend class Graph;
			friend class Output;
			friend class Node;
		protected:
			Input(Node* owner);
			Input();

			virtual void remove();

		public:
			virtual void on_put();
		private:
			SERIALIZE_DECL();
		};

		class Output : public Parameter
		{
		public:
			using ptr = std::shared_ptr<Output>;
		private:
			friend class Graph;
			friend class Node;
		protected:
			Output(Node* owner);
			Output();

		public:
			virtual ~Output();
			virtual void remove();
			virtual void on_put();
		private:
			SERIALIZE_DECL();
		};

		class Window : public shared_object<Window>, public Listenable
		{
		public:
			using ptr = std::shared_ptr<Window>;
			Graph* owner = nullptr;

			std::string name;
			vec2 pos = vec2(10, 10);
			vec2 size = vec2(10, 10);

			static ptr create_default()
			{
				return std::make_shared<Window>();
			}

			Graph* get_graph()
			{
				return owner;
			}

			virtual ~Window() {};
			virtual void on_add(Graph* g);
			virtual void on_remove();

			void remove();

			virtual void on_tell(GraphListener* listener) override;

		private:
			SERIALIZE_DECL();
		};

		class Node : public Window
		{
			friend class Graph;
			friend class Input;
			friend class Output;
			friend class Connection;
			friend struct Parameter;
			friend class GraphContext;

			int received_inputs = 0;

		protected:
			virtual void reset_for();

			bool start_if_output = false;
			void shutdown();

			std::vector<Input::ptr> input_parametres;
			std::vector<Output::ptr> output_parametres;

			virtual bool test_start();

			virtual void on_input(Input* i);

			virtual void on_output(Output* i);

			virtual void on_remove();

		public:
			virtual unsigned int get_id();

			unsigned int get_graph_id();

			virtual void on_done(GraphContext*);
			virtual void on_start(GraphContext*);
			using ptr = std::shared_ptr<Node>;

			template<class T = StrictParameter>
			Input::ptr register_input(std::string name = "unnamed parameter", const T& param = T())
			{
				for (auto i : input_parametres)
				{
					if (i->name == name)
						return i;
				}

				Input::ptr i(new Input(this));
				i->name = name;
				i->type = std::make_unique<T>(param);
				input_parametres.push_back(i);

				for (auto listener : listeners)
					listener->on_add_input(i.get());

				return i;
			}

			template<class T = StrictParameter>
			Output::ptr register_output(std::string name = "unnamed parameter", const T& param = T())
			{
				Output::ptr p(new Output(this));
				p->type = std::make_unique<T>(param);
				p->name = name;
				output_parametres.push_back(p);

				for (auto listener : listeners)
					listener->on_add_output(p.get());

				return p;
			}

			virtual void remove_input(Input::ptr);
			virtual void remove_output(Output::ptr);

			Input::ptr get_input(int i);
			Output::ptr get_output(int i);

			bool has_inputs()
			{
				return !input_parametres.empty();
			}

			bool has_outputs()
			{
				return !output_parametres.empty();
			}

			// True if any input is neither linked, directly set, nor backed by a default_value, so the node
			// cannot produce a meaningful result. The editor flags such nodes (see component_window::draw).
			bool is_broken()
			{
				for (auto& i : input_parametres)
					if (i->enabled && !i->has_input() && !i->has_value() && !i->has_default())
						return true;

				return false;
			}

		protected:
			virtual void operator()(GraphContext*) = 0;

		public:
			Node() = default;

			virtual ~Node();

		private:
			SERIALIZE_DECL();

			virtual void on_tell(GraphListener* listener) override;
		};

		class GraphInput : public Input
		{
		public:
			using ptr = std::shared_ptr<GraphInput>;
			bool link(Parameter::ptr i) override;
			GraphInput();
			GraphInput(Node* n);

			bool can_link(Parameter* o);

		private:
			SERIALIZE_DECL();
		};

		class GraphOutput : public Output
		{
		public:
			using ptr = std::shared_ptr<GraphOutput>;

			GraphOutput();
			GraphOutput(Node* n);

			virtual bool can_link(Parameter* o);
		private:
			SERIALIZE_DECL();
		};

		class GraphContext
		{
		protected:
			virtual ~GraphContext() = default;

			void run(Node* node);

		public:
			virtual Graph* create_graph();
			virtual void add_task(Node* node);
		};

		class Graph : public Node
		{
			friend class Node;
			friend class Connection;
		protected:
			std::set<std::shared_ptr<Node>> nodes;
			std::set<std::shared_ptr<Window>> windows;

			std::set<Connection::ptr> connections;

			size_t output_count;
			size_t connected_outputs;

			virtual void operator()(GraphContext*) override;
			virtual void on_output(Output* i) override;

			virtual void on_finish();

			virtual void add_task(Node* node);
		public:
			virtual std::list<Node::ptr> on_drop(my_variant value);
			GraphContext* context = nullptr;

			bool start_child_nodes = false;
			vec2 pos_in = vec2(0, 0);
			vec2 pos_out = vec2(200, 0);

			vec2 cam_pos = vec2(0, 0);
			using ptr = std::shared_ptr<Graph>;

			void register_node(std::shared_ptr<Window> node);
			void remove_node(std::shared_ptr<Window> node);

			void clear();

			template<ClassParameterType T = StrictParameter>
			Input::ptr register_input(std::string name, const T& param = T())
			{
				GraphInput::ptr i(new GraphInput(this));
				i->name = name;
				i->type = std::make_unique<T>(param);
				input_parametres.push_back(i);

				for (auto listener : listeners)
					listener->on_add_input(i.get());

				return i;
			}

			template<ClassParameterType T = StrictParameter>
			Output::ptr register_output(std::string name, const T& param = T())
			{
				Output::ptr p(new GraphOutput(this));
				p->type = std::make_unique<T>(param);
				p->name = name;
				output_parametres.push_back(p);

				for (auto listener : listeners)
					listener->on_add_output(p.get());

				return p;
			}

			void auto_layout();
			void place_node(Node* n);
			Graph();

			virtual ~Graph();

			virtual void reset_for();
			virtual void start(GraphContext* context);

			virtual void add_listener(GraphListener* listener, bool) override;

			// With start_if_output on, a node only runs if something reads its output (see Node::test_start),
			// which removes unused branches from the compiled shader. A preview compile wants every node's
			// value, so it turns this off for its run and restores it after. Recurses into nested subgraphs.
			void set_start_if_output_recursive(bool v);

		private:
			SERIALIZE_DECL();
		};

		template<class T>
		class GraphNode : public Node
		{
			virtual void operator()(GraphContext* type) override
			{
				(*this)(static_cast<T*>(type));
			}

			virtual void on_done(GraphContext* type) override { on_done(static_cast<T*>(type)); };
			virtual void on_start(GraphContext* type) override { on_start(static_cast<T*>(type)); };
		protected:
			virtual void operator()(T* type) = 0;
			virtual void on_done(T* type) { Node::on_done(type); };
			virtual void on_start(T* type) { Node::on_start(type); };
		private:
			SERIALIZE()
			{
				SAVE_PARENT(Node);
			}
		};

		template<class C>
		struct ContextOptions
		{
			using ContextType = C;
			using GraphType = Graph;

			using NodeType = GraphNode<ContextType>;
		};

		using ContextDefault = ContextOptions<GraphContext>;
	}
}
