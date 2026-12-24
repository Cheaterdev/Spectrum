module Core:Tree;

import stl.core;
import :Singleton;
import :Events;
import :Data;
import :ObjectViewer;
import :UniqueVector;

VariableBase::VariableBase(std::string name) : name(name) {}

std::string VariableBase::get_name()
{
	return name;
}

namespace
{
	// Per-thread so the (thread-confined, single-threaded-at-setup) push/pop
	// discipline can't be corrupted by another thread constructing a named
	// VariableContext concurrently.
	thread_local std::vector<VariableContext*> context_scope_stack;
}

VariableContext::VariableContext() : name(L"global") {}

VariableContext::VariableContext(std::wstring name) : name(name)
{
	VariableContext* parent = context_scope_stack.empty()
		? &singleton<VariableContext>::get()
		: context_scope_stack.back();

	parent->add_child(this);
}

VariableContext::~VariableContext()
{
	remove_from_parent();
}

std::unique_ptr<VariableContext> VariableContext::create(std::wstring name)
{
	return std::unique_ptr<VariableContext>(new VariableContext(std::move(name)));
}

VariableContext::Scope::Scope(VariableContext& context) : context(context)
{
	context_scope_stack.push_back(&context);
}

VariableContext::Scope::~Scope()
{
	ASSERT(!context_scope_stack.empty() && context_scope_stack.back() == &context);
	context_scope_stack.pop_back();
}

std::wstring VariableContext::get_name() const
{
	return name;
}

void VariableContext::add(VariableBase* v)
{
	variables.insert(v);
}

void VariableContext::remove(VariableBase* v)
{
	variables.erase(v);
}

template class events::event<BaseTree*>;
template class Tree<VariableContext, std::set<VariableContext*>>;
template class Tree<member_item, my_unique_vector<std::shared_ptr<member_item>>>;
template class Variable<bool>;
template class Variable<float>;
template class Variable<int>;
