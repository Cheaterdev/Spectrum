export module Core:Holdable;

import :Data;
import stl.core;

export
{
	class holder
	{
		std::map<std::type_index, my_variant> objects;
	public:
		template<class T>
		T& get_or_create()
		{
			my_variant& obj = objects[std::type_index(typeid(T))];

			if (!obj.exists())
			{
				obj.create<T>();
			}

			return obj.get<T>();
		}

		holder clone();
	};

	// Redirects get_context<T>() to the context type actually stored, for a T that
	// is a base a hand-written context inherits from (e.g. Table::Frame::ViewportContext,
	// with ViewportInfo : Table::Frame::ViewportContext holding the live instance).
	// Identity unless specialized; the specialization goes next to the derived type.
	template<class T>
	struct context_type_for
	{
		using type = T;
	};

	template<class T>
	using real_context_type = typename context_type_for<T>::type;

	class universal_context
	{
		::holder holder;

	public:
		universal_context() = default;

		template<class T>
		T& get_context()
		{
			return static_cast<T&>(holder.get_or_create<real_context_type<T>>());
		}

		universal_context clone();
	};
}
