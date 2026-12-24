export module Core:Trackable;

import stl.core;

import :StateContext;

export
{
	struct tracked_object_state
	{
		bool used = false;

		void reset()
		{
			used = false;
			alias_ended = false;
		}

		bool alias_ended = false;
	};

	template<class T>
	class trackable : public object_state<tracked_object_state>
	{
	public:
		mutable std::shared_ptr<T> tracked_info;

		trackable()
		{
			tracked_info = std::make_shared<T>();
		}

		virtual ~trackable() {};

		std::shared_ptr<T> get_tracked() const
		{
			return tracked_info;
		}
	};

	// Anything carrying per-context state that is (or derives from)
	// tracked_object_state. Stated as a requirement on get_state rather than as
	// is_base_of<object_state<tracked_object_state>, T>, because a type is free to
	// extend the state with its own data -- e.g. HAL::Resource stores its
	// per-command-list barrier tracking in a TrackedResourceState. Those give
	// object_state<Derived>, which is an unrelated type to the template
	// machinery even though the state itself still IS-A tracked_object_state.
	template<class T>
	concept trackable_class = requires(T& obj, state_context* context)
	{
		{ obj.get_state(context) } -> std::convertible_to<tracked_object_state&>;
	};

	class tracked_object
	{
	public:
		using ptr = std::shared_ptr<tracked_object>;
		virtual ~tracked_object() {};
	};
}
