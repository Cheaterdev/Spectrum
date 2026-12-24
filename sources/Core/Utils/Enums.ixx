export module Core:Enums;

import stl.core;

export
{
	template<typename T>
	concept enum_type = std::is_enum_v<T>;

	// The bit operators below work only for enums that ask for them, with one line right after the enum, in its
	// namespace:
	//     enum class ResFlags : uint { ... };
	//     void enum_flags(ResFlags);
	// For an enum inside a class the line is `friend void enum_flags(Flags);`. The function is never defined.
	template<class T>
	concept flag_enum = enum_type<T> && requires(T t) { enum_flags(t); };

	template<flag_enum T>
	constexpr T operator ~(T l)
	{
		return static_cast<T>(~std::to_underlying(l));
	}

	template<flag_enum T>
	constexpr T operator |(T l, T r)
	{
		return static_cast<T>(std::to_underlying(l) | std::to_underlying(r));
	}

	template<flag_enum T>
	constexpr T operator &(T l, T r)
	{
		return static_cast<T>(std::to_underlying(l) & std::to_underlying(r));
	}

	template<flag_enum T>
	constexpr T& operator |=(T& l, T r)
	{
		return l = l | r;
	}

	template<flag_enum T>
	constexpr T& operator &=(T& l, T r)
	{
		return l = l & r;
	}

	// Is any bit set: check(flags & ResFlags::RenderTarget)
	template<flag_enum T>
	constexpr bool check(T flags)
	{
		return std::to_underlying(flags) != 0;
	}
}
