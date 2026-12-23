module Core:Events;

import stl.core;

namespace Events
{

// ---- Runner -----------------------------------------------------------------

bool Runner::has_tasks()
{
	return !tasks.empty();
}

void Runner::process_tasks()
{
	std::list<std::function<void()>> copy;
	{
		std::lock_guard<std::mutex> g(m);
		std::swap(copy, tasks);
	}

	for (auto& t : copy)
	{
		t();
	}
}

void Runner::run(std::function<void()> f)
{
	std::lock_guard<std::mutex> g(m);
	tasks.emplace_back(f);
}

// ---- prop_helper ------------------------------------------------------------

void prop_helper::clear_remove()
{
	remove_func = nullptr;
}

void prop_helper::unregister()
{
	if (remove_func)
		remove_func();
	remove_func = nullptr;
}

prop_helper::~prop_helper()
{
	unregister();
}

// ---- prop_handler -----------------------------------------------------------

void prop_handler::add_helper(prop_handler* handler, std::shared_ptr<prop_helper> helper)
{
	handler->helpers.push_back(helper);
}

void prop_handler::unregister(prop_handler* owner)
{
	for (auto& helper : owner->helpers)
	{
		if (helper->owner == this)
		{
			helper->unregister();
		}
	}
}

prop_handler::~prop_handler()
{
	helpers.clear();
}

// ---- event_base -------------------------------------------------------------

void event_base::attach(prop_handler* owner, std::shared_ptr<prop_helper> helper)
{
	std::lock_guard<std::mutex> g(m);

	auto h = helper.get();
	helper->owner = this;
	helper->runner = dynamic_cast<Runner*>(owner);
	helper->remove_func = [this, h]()
	{
		std::lock_guard<std::mutex> g(m);
		i_helpers.erase(std::find(i_helpers.begin(), i_helpers.end(), h));
	};
	i_helpers.emplace_back(h);

	add_helper(owner, helper);
}

bool event_base::has_handlers()
{
	std::lock_guard<std::mutex> g(m);
	return !i_helpers.empty();
}

event_base::~event_base()
{
	std::lock_guard<std::mutex> g(m);
	for (auto& p : i_helpers)
	{
		if (p)p->clear_remove();
	}
}

template class Event<>;
template class Event<bool>;
template class Event<float>;
template class Event<int>;

} // namespace Events
