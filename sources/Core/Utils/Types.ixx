export module Core:Types;

import stl.core;

export
{
	// Here rather than in Math, so that a module needing only these does not wait for all of Math to compile.
	using uint = unsigned int;
	using uint8 = std::uint8_t;
	using uint16 = std::uint16_t;
	using uint64 = std::uint64_t;

	using binary = std::vector<std::byte>;

	template<class T> using s_ptr = std::shared_ptr<T>;
	template<class T> using w_ptr = std::weak_ptr<T>;

	constexpr std::size_t operator ""_t(unsigned long long int x) { return x; }
	constexpr std::size_t operator ""_kb(unsigned long long int x) { return x * 1024; }
	constexpr std::size_t operator ""_mb(unsigned long long int x) { return x * 1024 * 1024; }
	constexpr std::size_t operator ""_gb(unsigned long long int x) { return x * 1024 * 1024 * 1024; }

	constexpr std::chrono::milliseconds operator ""_ms(unsigned long long ms)
	{
		return std::chrono::milliseconds(ms);
	}

	constexpr std::chrono::duration<long double, std::milli> operator ""_ms(long double ms)
	{
		return std::chrono::duration<long double, std::milli>(ms);
	}

	// Visitor of a std::variant made of lambdas.
	template<class... Ts> struct overloaded : Ts... { using Ts::operator()...; };

	template<class T> concept non_string = !std::is_convertible_v<T, std::string_view> && !std::is_convertible_v<T, std::wstring_view>;
	template<class T> concept have_equal = requires (T a, T b) { a == b; };
	template<class T> concept printable = requires (std::ostream& s, const T& t) { s << t; };
	template<class T> concept arithmetic = std::is_arithmetic_v<T>;

	template<class T>
	concept has_pretty_typename = requires()
	{
		std::remove_cvref_t<T>::get_typename();
	};

	template<class T>
	concept is_span = requires()
	{
		typename std::remove_cvref_t<T>::value_type;
		std::remove_cvref_t<T>::extent;
	};

	template<class T>
	std::string get_typename()
	{
		return typeid(std::remove_cvref_t<T>).name();
	}

	template<has_pretty_typename T>
	std::string get_typename()
	{
		return std::remove_cvref_t<T>::get_typename();
	}

	template<is_span T>
	std::string get_typename()
	{
		return get_typename<typename std::remove_cvref_t<T>::value_type>() + "[" + std::to_string(T::extent) + "]";
	}

	template<class T>
	std::string get_typename(const T&)
	{
		return typeid(std::remove_cvref_t<T>).name();
	}

	template<has_pretty_typename T>
	std::string get_typename(const T&)
	{
		return std::remove_cvref_t<T>::get_typename();
	}

	template<is_span T>
	std::string get_typename(const T& t)
	{
		return get_typename<typename std::remove_cvref_t<T>::value_type>() + "[" + std::to_string(t.size()) + "]";
	}
}
