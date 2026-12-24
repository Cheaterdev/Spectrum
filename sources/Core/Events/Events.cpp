module Core:Events;

import stl.core;

namespace Events
{
	// ---- Runner -----------------------------------------------------------------

	bool Runner::has_tasks()
	{
		std::lock_guard<std::mutex> g(m);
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
		// Explicitly, not by dropping the helpers: an event being fired on another thread holds a reference to the one it
		// is calling, and unregister() waits until that call is over.
		for (auto& helper : helpers)
			helper->unregister();
	}

	// ---- event_base -------------------------------------------------------------

	event_base::dispatch::dispatch(event_base& event) : event(event), g(event.m)
	{
		event.dispatching++;
	}

	event_base::dispatch::~dispatch()
	{
		if (--event.dispatching == 0)
			std::erase_if(event.listeners, [](const listener& l) { return !l.helper; });
	}

	void event_base::attach(prop_handler* owner, std::shared_ptr<prop_helper> helper)
	{
		std::lock_guard<std::recursive_mutex> g(m);

		auto h = helper.get();
		helper->owner = this;
		helper->runner = dynamic_cast<Runner*>(owner);
		helper->remove_func = [this, h]()
		{
			std::lock_guard<std::recursive_mutex> g(m);

			auto it = std::find_if(listeners.begin(), listeners.end(), [h](const listener& l) { return l.helper == h; });
			if (it == listeners.end())
				return;

			if (dispatching)
				*it = {};
			else
				listeners.erase(it);
		};
		listeners.push_back({ h, helper });

		add_helper(owner, helper);
	}

	bool event_base::has_handlers()
	{
		std::lock_guard<std::recursive_mutex> g(m);
		return std::any_of(listeners.begin(), listeners.end(), [](const listener& l) { return l.helper != nullptr; });
	}

	event_base::~event_base()
	{
		std::lock_guard<std::recursive_mutex> g(m);
		for (auto& l : listeners)
			if (auto helper = l.alive.lock())
				helper->clear_remove();
	}

	template class Event<>;
	template class Event<bool>;
	template class Event<float>;
	template class Event<int>;
}
