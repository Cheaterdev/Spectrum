export module Core:Holdable;

import :Data;
import stl.core;

export
{
	class Holder
	{
		std::map<std::type_index, MyVariant> objects;
	public:
		template<class T>
		T& get_or_create()
		{
			MyVariant& obj = objects[std::type_index(typeid(T))];

			if (!obj.exists())
			{
				obj.create<T>();
			}

			return obj.get<T>();
		}

		Holder clone();
	};

	// Redirects get_context<T>() to the context type actually stored, for a T that
	// is a base a hand-written context inherits from (e.g. Table::Frame::ViewportContext,
	// with ViewportInfo : Table::Frame::ViewportContext holding the live instance).
	// Identity unless specialized; the specialization goes next to the derived type.
	template<class T>
	struct ContextTypeFor
	{
		using type = T;
	};

	template<class T>
	using RealContextType = typename ContextTypeFor<T>::type;

	class UniversalContext
	{
		Holder holder;

	public:
		UniversalContext() = default;

		template<class T>
		T& get_context()
		{
			return static_cast<T&>(holder.get_or_create<RealContextType<T>>());
		}

		UniversalContext clone();
	};
}
