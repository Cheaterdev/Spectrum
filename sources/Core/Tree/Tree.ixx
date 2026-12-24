export module Core:Tree;

export import :Singleton;
export import :Events;
export import stl.core;
export import :Data;
import magic_enum;

export class base_tree
{
public:
	Events::Event<> event_on_add;
	Events::Event<> event_on_remove;
	Events::Event<base_tree*> event_on_add_child;
	Events::Event<base_tree*> event_on_remove_child;

protected:
	virtual void on_add()
	{
		event_on_add();
	}

	virtual void on_remove()
	{
		event_on_remove();
	}

	virtual void added_child(base_tree* obj)
	{
		event_on_add_child(obj);
	}

	virtual void removed_child(base_tree* obj)
	{
		event_on_remove_child(obj);
	}

public:
	virtual std::wstring get_name() const
	{
		return L"some_tree_item";
	}
};

template<class P, class T>
class tree_selector;

template<class T>
concept pointer_type = std::is_pointer<T>::value;

template<class T>
concept shared_ptr_type = !std::is_pointer<T>::value;

template<pointer_type P, class T>
struct tree_selector<P, T>
{
};

template<shared_ptr_type P, class T>
struct tree_selector<P, T> : public SharedObject<T>
{
};

export template<class T, class _child_holder, class ...Args>
class tree : public tree_selector<typename _child_holder::value_type, tree<T, _child_holder, Args...>>, public base_tree, public Args...
{
	friend T;
	friend tree<T, _child_holder, Args...>;

protected:
	using tree_base = tree<T, _child_holder, Args...>;
	_child_holder childs;

	_child_holder real_childs;

	using element_type = typename _child_holder::value_type;
	T* parent = nullptr;

private:
	void release_childs();

public:
	// The member functions are defined outside the class so that `extern template` works, see Events::Event.
	virtual bool is_parent(base_tree* obj);
	virtual T* get_child(int i);
	virtual size_t get_child_count();

	_child_holder& get_childs()
	{
		return childs;
	}

	// Stays in the class: defined outside, MSVC finds `~tree` ambiguous in files that use GUI::Elements (its own `tree`).
	virtual ~tree() { release_childs(); }
	virtual int calculate_depth();
	virtual void remove_all();

	bool has_parent() const
	{
		return !!parent;
	}

	element_type get_parent();

	template<class T2 = T>
	auto get_root()
	{
		auto root = this;

		while (root->parent)
			root = root->parent;

		return root->template get_ptr<T2>();
	}

	virtual void on_add(T* _parent);
	virtual void on_parent_removed();
	virtual void on_remove();
	virtual void add_child(element_type obj);
	virtual void remove_child(element_type obj);
	virtual void remove_from_parent();

	template<class M = T>
	auto get_ptr()
	{
		if constexpr (std::is_pointer<element_type>::value)
			return dynamic_cast<M*>(this);
		else
			return std::dynamic_pointer_cast<M>(this->shared_from_this());
	}

	virtual void iterate2(std::function<bool(T*)>& f);
	virtual void iterate(std::function<bool(T*)> f);
};

// `::tree` because some importing files also see GUI::Elements::tree, and MSVC looks the name up again there.
template<class T, class _child_holder, class ...Args>
bool ::tree<T, _child_holder, Args...>::is_parent(base_tree* obj)
{
	if (static_cast<base_tree*>(this) == obj)
		return true;

	if (!parent)
		return false;

	return parent->is_parent(obj);
}

template<class T, class _child_holder, class ...Args>
T* ::tree<T, _child_holder, Args...>::get_child(int i)
{
	auto it = get_childs().begin();
	// Not std::advance: it is compiled again in every file that sees a tree, 20 ms each.
	if constexpr (requires { it += i; })
		it += i;
	else
		while (i-- > 0) ++it;

	if constexpr (std::is_pointer<element_type>::value)
		return *it;
	else
		return it->get();
}

template<class T, class _child_holder, class ...Args>
auto ::tree<T, _child_holder, Args...>::get_child_count() -> size_t
{
	return get_childs().size();
}

template<class T, class _child_holder, class ...Args>
void ::tree<T, _child_holder, Args...>::release_childs()
{
	for (auto& c : childs)
	{
		c->on_remove();
		c->on_parent_removed();
	}
}

template<class T, class _child_holder, class ...Args>
int ::tree<T, _child_holder, Args...>::calculate_depth()
{
	int counter = 0;

	tree_base* p = parent;
	while (p)
	{
		counter++;
		p = p->parent;
	}

	return counter;
}

template<class T, class _child_holder, class ...Args>
void ::tree<T, _child_holder, Args...>::remove_all()
{
	release_childs();

	childs.clear();
	real_childs.clear();
}

template<class T, class _child_holder, class ...Args>
auto ::tree<T, _child_holder, Args...>::get_parent() -> element_type
{
	if (parent)
		return parent->get_ptr();

	return nullptr;
}

template<class T, class _child_holder, class ...Args>
void ::tree<T, _child_holder, Args...>::on_add(T* _parent)
{
	base_tree::on_add();
	this->parent = _parent;
}

template<class T, class _child_holder, class ...Args>
void ::tree<T, _child_holder, Args...>::on_parent_removed()
{
	parent = nullptr;
}

template<class T, class _child_holder, class ...Args>
void ::tree<T, _child_holder, Args...>::on_remove()
{
	base_tree::on_remove();
}

template<class T, class _child_holder, class ...Args>
void ::tree<T, _child_holder, Args...>::add_child(element_type obj)
{
	obj->remove_from_parent();

	real_childs.insert(obj);
	childs.insert(obj);
	obj->on_add(static_cast<T*>(this));
}

template<class T, class _child_holder, class ...Args>
void ::tree<T, _child_holder, Args...>::remove_child(element_type obj)
{
	childs.erase(obj);
	real_childs.erase(obj);
	obj->on_parent_removed();
	obj->on_remove();
}

template<class T, class _child_holder, class ...Args>
void ::tree<T, _child_holder, Args...>::remove_from_parent()
{
	if (parent)
		parent->remove_child(get_ptr());
}

template<class T, class _child_holder, class ...Args>
void ::tree<T, _child_holder, Args...>::iterate2(std::function<bool(T*)>& f)
{
	if (f(static_cast<T*>(this)))
	{
		for (auto& c : childs)
			c->iterate(f);
	}
}

template<class T, class _child_holder, class ...Args>
void ::tree<T, _child_holder, Args...>::iterate(std::function<bool(T*)> f)
{
	iterate2(f);
}

// What a Variable's number means, so the Properties panel can show "64 MB" instead of 67108864.
export enum class VariableUnit
{
	None,
	Bytes,
};

export class VariableBase
{
	std::string name;

public:
	VariableUnit unit = VariableUnit::None;

	VariableBase(std::string name);
	virtual ~VariableBase() = default;
	std::string get_name();

	// The enum of a Variable<T>, for GUI code that builds a combo box: it only has a VariableBase& and cannot
	// dynamic_cast to an unknown enum type. An empty name list means "not an enum".
	virtual std::vector<std::string> get_enum_names() const { return {}; }
	virtual int get_enum_index() const { return -1; }
	virtual void set_enum_index(int index) {}

	// Fires when the value changes, for code that only has a VariableBase&. With the concrete Variable<T>& use its
	// on_change, which also carries the new value.
	Events::Event<> on_changed;

	virtual bool is_default() const = 0;
	virtual void reset_to_default() = 0;
};

export class VariableContext : public tree<VariableContext, std::set<VariableContext*>>, public Singleton<VariableContext>
{
	friend class Singleton<VariableContext>;
	std::wstring name;

	VariableContext();
protected:
	VariableContext(std::wstring name);
public:
	// Public, unlike the constructor: the unique_ptr that create() returns has to call it.
	virtual ~VariableContext();

	std::wstring get_name() const override;

	std::set<VariableBase*> variables;
	void add(VariableBase* v);
	void remove(VariableBase* v);

	// A named context the caller owns, for a class that does not derive VariableContext itself. The tree stores raw
	// pointers, so the object must stay at its address while anything is parented under it: keep the unique_ptr.
	static std::unique_ptr<VariableContext> create(std::wstring name);

	// While alive, any VariableContext constructed with a name attaches under `context` instead of the global root, so
	// that several instances of one class (mesh_renderer) can be told apart by where they are constructed. Scopes nest
	// and must be destroyed in LIFO order.
	//
	// Takes an existing context instead of owning one: what is constructed under it usually outlives the statement
	// a Scope wraps, and destroying the context with the Scope would orphan all of it. Pass a persistent context
	// (a base-class `this`, or one from create()), not a temporary.
	class Scope
	{
		VariableContext& context;
	public:
		explicit Scope(VariableContext& context);
		~Scope();
	};
};

extern template class Events::Event<base_tree*>;
extern template class tree<VariableContext, std::set<VariableContext*>>;

export template<class T>
class Variable : public VariableBase
{
	T value;
	T default_value;
	VariableContext* context;

	// Only meaningful when constrained is true.
	T range_min{};
	T range_max{};
	bool constrained = false;

	static T clamp(const T& v, const T& lo, const T& hi)
	{
		return v < lo ? lo : (v > hi ? hi : v);
	}

public:
	// Fires with the new value whenever it changes, from a widget, code or reset_to_default(), so that a GUI row stays
	// in sync with changes it did not make itself.
	// By value, not by reference: T is always small here (bool, float, enums), and Event<const T&> has
	// reference-lifetime traps (see prop_t_helper::run).
	Events::Event<T> on_change;

	Variable(const T& def, std::string name, VariableContext* context);
	Variable(const T& def, std::string name, VariableContext* context, VariableUnit unit);

	// Constrained: the value is clamped to [min, max] here and on every assignment.
	Variable(const T& def, std::string name, VariableContext* context, T min, T max);
	Variable(const T& def, std::string name, VariableContext* context, T min, T max, VariableUnit unit);

	~Variable();

	operator T() const
	{
		return value;
	}

	const T operator=(const T& r);

	bool has_range() const { return constrained; }
	T get_min() const { return range_min; }
	T get_max() const { return range_max; }

	T get_default() const { return default_value; }
	bool is_default() const override;
	void reset_to_default() override;

	std::vector<std::string> get_enum_names() const override;
	int get_enum_index() const override;
	void set_enum_index(int index) override;
};

template<class T>
Variable<T>::Variable(const T& def, std::string name, VariableContext* context) :
	value(def), default_value(def), VariableBase(name), context(context)
{
	context->add(this);
}

template<class T>
Variable<T>::Variable(const T& def, std::string name, VariableContext* context, VariableUnit unit) :
	Variable(def, name, context)
{
	this->unit = unit;
}

template<class T>
Variable<T>::Variable(const T& def, std::string name, VariableContext* context, T min, T max) :
	value(clamp(def, min, max)), default_value(clamp(def, min, max)), VariableBase(name), context(context),
	range_min(min), range_max(max), constrained(true)
{
	context->add(this);
}

template<class T>
Variable<T>::Variable(const T& def, std::string name, VariableContext* context, T min, T max, VariableUnit unit) :
	Variable(def, name, context, min, max)
{
	this->unit = unit;
}

template<class T>
Variable<T>::~Variable()
{
	context->remove(this);
}

template<class T>
const T Variable<T>::operator=(const T& r)
{
	T clamped = constrained ? clamp(r, range_min, range_max) : r;

	if (!(value == clamped))
	{
		value = clamped;
		on_change(value);
		on_changed();
	}

	return clamped;
}

template<class T>
bool Variable<T>::is_default() const
{
	return value == default_value;
}

template<class T>
void Variable<T>::reset_to_default()
{
	*this = default_value;
}

template<class T>
std::vector<std::string> Variable<T>::get_enum_names() const
{
	if constexpr (std::is_enum_v<T>)
	{
		auto names = magic_enum::enum_names<T>();
		return std::vector<std::string>(names.begin(), names.end());
	}
	else
		return {};
}

template<class T>
int Variable<T>::get_enum_index() const
{
	if constexpr (std::is_enum_v<T>)
	{
		auto index = magic_enum::enum_index(value);
		return index.has_value() ? (int)index.value() : -1;
	}
	else
		return -1;
}

template<class T>
void Variable<T>::set_enum_index(int index)
{
	if constexpr (std::is_enum_v<T>)
	{
		auto values = magic_enum::enum_values<T>();
		if (index >= 0 && index < (int)values.size())
			*this = values[index];
	}
}

extern template class Variable<bool>;
extern template class Variable<float>;
extern template class Variable<int>;
